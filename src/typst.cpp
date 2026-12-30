#include "typst.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

using RE = QRegularExpression;

bool looksLikeTypst(const QString &text)
{
    static const RE only(R"(^\$.+\$$|\b(sum|product|integral|lim|log|ln|sin|cos|tan)\s*[_^]|\b(frac|binom|root)\s*\(|[\d)]\s*dot\s|\boo\b)");
    static const RE noDigits(R"(^[^\d]*\b(sqrt|abs|exp|ln|log|sin|cos|tan)\s*\([^\d]*\)[^\d]*$)");
    return text.contains(only) || text.contains(noDigits);
}

namespace {

// Each method reads one piece of the input and returns it in the engine's notation. Every piece comes
// back in brackets, so the engine's own precedence never matters.
struct Parser {
    QStringList tokens;
    qsizetype at = 0;
    int depth = 0;
    bool ok = true;
    QSet<QString> free; // variables no sum, integral or limit has claimed yet

    QString peek() const { return tokens.value(at); }
    bool take(const QString &token)
    {
        if (peek() != token) return false;
        ++at;
        return true;
    }
    QString fail() { ok = false; return {}; }
    void expect(const QString &token) { if (!take(token)) ok = false; }

    static bool isVariable(const QString &t) { return t.size() == 1 && t[0].isLetter() && t != "e" && t != "π"; }
    // The end of an integral: "dif x" or "dx"
    static bool isDifferential(const QString &t) { return t == "dif" || (t.size() == 2 && t[0] == u'd' && t[1].isLetter()); }
    static QString call(const QString &name, const QStringList &args) { return name + '(' + args.join(", ") + ')'; }

    bool startsFactor() const
    {
        static const QSet<QString> operators = {"dot", "times", "div"};
        const QString t = peek();
        return !t.isEmpty() && (t[0].isLetterOrNumber() || t[0] == u'.' || t == "(") && !operators.contains(t) && !isDifferential(t);
    }

    QString sum()
    {
        QString out = term();
        while (ok && (peek() == "+" || peek() == "-")) {
            const QString sign = tokens[at++];
            out += ' ' + sign + ' ' + term();
        }
        return '(' + out + ')';
    }

    // Two things side by side are multiplied
    QString term()
    {
        QString out = factor();
        while (ok) {
            if (take("*") || take("dot") || take("times")) out = '(' + out + " * " + factor() + ')';
            else if (take("/") || take("div")) out = '(' + out + " / " + factor() + ')';
            else if (startsFactor()) out = '(' + out + " * " + factor() + ')';
            else break;
        }
        return out;
    }

    QString factor()
    {
        if (++depth > 100) return fail();
        QString out;
        if (take("-")) out = "(-" + factor() + ')';
        else if (take("+")) out = factor();
        else out = power();
        --depth;
        return out;
    }

    QString power()
    {
        QString out = atom();
        while (ok && take("!")) out = '(' + out + "!)";
        if (ok && take("^")) out = '(' + out + '^' + factor() + ')';
        return out;
    }

    QStringList arguments()
    {
        QStringList out;
        expect("(");
        do out << sum(); while (ok && take(","));
        expect(")");
        return out;
    }

    // What follows _ or ^ on an operator: one thing, or anything in brackets
    QString limit()
    {
        if (take("-")) return "(-" + limit() + ')';
        return atom();
    }

    QString atom()
    {
        const QString t = peek();
        if (!ok || t.isEmpty()) return fail();
        ++at;
        if (t[0].isDigit() || t[0] == u'.') return t;
        if (t == "(") {
            const QString inside = sum();
            expect(")");
            return inside;
        }
        if (t == "sum" || t == "product") return series(t);
        if (t == "integral") return integral();
        if (t == "lim") return limitOf();

        static const QHash<QString, QString> constants = {{"pi", "pi"}, {"π", "pi"}, {"e", "e"}, {"oo", "infinity"}, {"infinity", "infinity"}, {"tau", "(2 * pi)"}};
        if (constants.contains(t)) return constants[t];
        if (isVariable(t)) {
            free.insert(t);
            return '\\' + t;
        }
        return function(t);
    }

    QString function(const QString &name)
    {
        if (name == "frac" || name == "binom" || name == "root") {
            const QStringList a = arguments();
            if (a.size() != 2) return fail();
            if (name == "frac") return '(' + a[0] + " / " + a[1] + ')';
            return name == "binom" ? call("binomial", a) : call("root", {a[1], a[0]}); // Typst puts the index first
        }
        static const QHash<QString, QString> names = {
            {"sqrt", "sqrt"}, {"abs", "abs"}, {"floor", "floor"}, {"ceil", "ceil"}, {"round", "round"}, {"exp", "exp"}, {"ln", "ln"}, {"log", "log10"},
            {"sin", "sin"}, {"cos", "cos"}, {"tan", "tan"}, {"arcsin", "arcsin"}, {"arccos", "arccos"}, {"arctan", "arctan"},
            {"sinh", "sinh"}, {"cosh", "cosh"}, {"tanh", "tanh"}, {"min", "min"}, {"max", "max"}, {"gcd", "gcd"}, {"lcm", "lcm"},
        };
        if (!names.contains(name)) return fail();
        QString base, exponent;
        if (name == "log" && take("_")) base = limit();
        if (take("^")) exponent = limit(); // sin^2(x)
        QStringList a = peek() == "(" ? arguments() : QStringList{power()}; // sin x
        static const QSet<QString> several = {"min", "max", "gcd", "lcm"};
        if (!several.contains(name) && a.size() != 1) return fail();
        if (!base.isEmpty()) a << base;
        const QString out = call(base.isEmpty() ? names[name] : "log", a);
        return exponent.isEmpty() ? out : '(' + out + '^' + exponent + ')';
    }

    // The body of a sum is the next term: "sum_(k=1)^3 k + 1" adds the 1 once
    QString series(const QString &name)
    {
        QString variable, from, to;
        for (int i = 0; i < 2 && ok; ++i) {
            if (variable.isEmpty() && take("_")) {
                expect("(");
                variable = tokens.value(at++);
                if (!isVariable(variable)) return fail();
                expect("=");
                from = sum();
                expect(")");
            } else if (to.isEmpty() && take("^")) {
                to = limit();
            } else return fail();
        }
        return bind(name, variable, term(), {from, to});
    }

    QString integral()
    {
        QString from, to;
        for (int i = 0; i < 2 && ok; ++i) {
            if (from.isEmpty() && take("_")) from = limit();
            else if (to.isEmpty() && take("^")) to = limit();
            else return fail();
        }
        const QString body = sum(), d = tokens.value(at++);
        if (!ok || !isDifferential(d)) return fail();
        const QString variable = d == "dif" ? tokens.value(at++) : d.sliced(1);
        return isVariable(variable) ? bind("integrate", variable, body, {from, to}) : fail();
    }

    QString limitOf()
    {
        expect("_");
        expect("(");
        const QString variable = tokens.value(at++);
        if (!isVariable(variable)) return fail();
        expect("->");
        const QString towards = sum();
        expect(")");
        return bind("limit", variable, term(), {towards});
    }

    QString bind(const QString &name, const QString &variable, const QString &body, const QStringList &range)
    {
        free.remove(variable);
        return call(name, QStringList{body} + range + QStringList{'\\' + variable});
    }
};

} // namespace

QString fromTypst(const QString &text)
{
    QString s = text.trimmed();
    if (s.size() > 2 && s.startsWith(u'$') && s.endsWith(u'$')) s = s.sliced(1, s.size() - 2).trimmed();
    s.replace(u'∞', " oo ");

    Parser p;
    static const RE token(R"(\s*(\d+(?:\.\d+)?|\.\d+|\p{L}+|->|[-+*/^_=(),!])\s*)");
    for (qsizetype at = 0; at < s.size();) {
        const auto m = token.match(s, at, RE::NormalMatch, RE::AnchorAtOffsetMatchOption);
        if (!m.hasMatch()) return {};
        p.tokens << m.captured(1);
        at = m.capturedEnd();
    }
    const QString out = p.sum();
    return p.ok && p.at == p.tokens.size() && p.free.isEmpty() ? out : QString();
}
