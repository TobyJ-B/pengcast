#include "calc.h"
#include "typst.h"

#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QTimeZone>
#include <libqalculate/qalculate.h>

using RE = QRegularExpression;
static RE re(const QString &pattern) { return RE(pattern, RE::CaseInsensitiveOption); }

static const QString Number = R"((\d[\d,]*(?:\.\d+)?|\.\d+))";

// Names people type for units, as the engine spells them
static QString unitName(const QString &unit, bool temperature, bool money)
{
    static const QHash<QString, QString> names = {
        {"lbs", "lb"}, {"pounds", "lb"}, {"pound", "lb"}, {"kgs", "kg"}, {"kilos", "kg"}, {"mins", "min"}, {"secs", "s"}, {"sec", "s"},
        {"hrs", "h"}, {"hr", "h"}, {"inches", "in"}, {"mph", "mi/h"}, {"kph", "km/h"}, {"kmh", "km/h"}, {"litres", "L"}, {"litre", "L"},
        {"metres", "m"}, {"metre", "m"}, {"kilometres", "km"}, {"kilometre", "km"}, {"centimetres", "cm"}, {"millimetres", "mm"},
        {"kb", "kB"}, {"mb", "MB"}, {"gb", "GB"}, {"tb", "TB"}, {"pb", "PB"}, {"kib", "KiB"}, {"mib", "MiB"}, {"gib", "GiB"}, {"tib", "TiB"},
        {"dollars", "USD"}, {"dollar", "USD"}, {"bucks", "USD"}, {"euros", "EUR"}, {"euro", "EUR"}, {"yen", "JPY"}, {"quid", "GBP"},
        {"bitcoin", "BTC"}, {"bitcoins", "BTC"}, {"btc", "BTC"}};
    static const QHash<QString, QString> degrees = {{"f", "fahrenheit"}, {"°f", "fahrenheit"}, {"c", "celsius"}, {"°c", "celsius"}, {"k", "kelvin"}};
    static const QStringList currencies = {"usd", "eur", "gbp", "jpy", "cny", "inr", "aud", "cad", "chf", "nzd", "sek", "nok", "dkk", "pln", "czk",
                                           "huf", "try", "brl", "mxn", "zar", "sgd", "hkd", "krw", "thb", "ils", "ron", "bgn", "idr", "myr", "php"};
    const QString key = unit.toLower();
    if (temperature && degrees.contains(key)) return degrees[key];
    if (money && (key == "pounds" || key == "pound")) return "GBP";
    if (currencies.contains(key)) return key.toUpper();
    return names.value(key, unit);
}

QString toExpression(const QString &text)
{
    QString s = text.simplified();
    s.remove(re("^(what is|what's|calculate|calc)\\s+")).remove(re("\\s*[=?]+$"));
    s.replace(u'×', u'*').replace(u'÷', u'/').replace(u'−', u'-').replace(u'–', u'-');
    if (s.size() > 200) return {};
    if (looksLikeTypst(s)) return fromTypst(s);
    if (!s.contains(RE("\\d"))) return {};
    if (s.contains(RE("^\\d{1,4}([-/.])\\d{1,2}\\1\\d{1,4}$"))) return {}; // a date
    if (s.contains(RE("[-+*/^(,.]$"))) return {};                          // still typing

    s.replace(RE("(?<=\\d),(?=\\d{3}(\\D|$))"), "");
    s.replace(re(Number + "\\s*%\\s*off\\s+(.+)$"), "(\\2) * (1 - \\1/100)");
    s.replace(re(Number + "\\s*%\\s*of\\s+(.+)$"), "(\\1/100) * (\\2)");
    s.replace(re("\\b(?:the )?square root of\\s+" + Number), "sqrt(\\1)");
    s.replace(re("\\b(?:the )?cube root of\\s+" + Number), "cbrt(\\1)");
    s.replace(re("\\s+squared\\b"), "^2").replace(re("\\s+cubed\\b"), "^3");
    s.replace(re("\\s+to the power of\\s+"), "^");
    s.replace(re("\\s+plus\\s+"), " + ").replace(re("\\s+minus\\s+"), " - ");
    s.replace(re("\\s+(times|multiplied by)\\s+"), " * ").replace(re("\\s+(divided by|over)\\s+"), " / ");
    s.replace(re("(?<=\\d)\\s*x\\s*(?=\\d)"), " * ");
    s.replace(re("\\blog\\s*\\("), "log10(");

    // "10ft in m": the last in/to/as is a conversion
    QString target;
    const auto m = re("^(.*\\d.*?)\\s+(?:in|to|into|as)\\s+([^\\d]\\S*(?:\\s+\\S+)?)$").match(s);
    if (m.hasMatch()) {
        s = m.captured(1);
        target = m.captured(2);
    }
    static const RE moneyWords = re("[$£€¥]|\\b(usd|eur|gbp|jpy|cny|inr|aud|cad|chf|dollars?|euros?|yen|quid|btc|bitcoins?)\\b");
    const bool money = (s + ' ' + target).contains(moneyWords);
    const bool temperature = !target.isEmpty() && target.contains(re("^°?(f|c|k|fahrenheit|celsius|kelvin)$"));

    // Split "10ft" and translate each word
    QString out;
    qsizetype at = 0;
    auto words = RE("0x[0-9a-fA-F]+|0b[01]+|\\d[\\d.]*(?:[eE][-+]?\\d+)?|°?\\p{L}+").globalMatch(s);
    while (words.hasNext()) {
        const auto w = words.next();
        out += QStringView(s).sliced(at, w.capturedStart() - at);
        const QString word = w.captured();
        if (word[0].isDigit()) out += word;
        else out += (!out.isEmpty() && out.back().isDigit() ? " " : "") + unitName(word, temperature, money);
        at = w.capturedEnd();
    }
    out += QStringView(s).sliced(at);
    if (target.isEmpty())
        return out.contains(RE("[-+*/^%!]|\\w\\(")) ? out : QString();
    return out + " to " + unitName(target, temperature, money);
}

// --- Dates and times

struct Place {
    QTimeZone zone;
    bool several = false; // the country has other times too
};

// Places the time zone database has no name for, or where its first zone isn't the obvious one
static const QPair<const char *, const char *> Places[] = {
        {"Europe/London", "ldn,uk,u.k.,britain,great britain,england,scotland,wales,northern ireland,united kingdom,bst,edinburgh,glasgow,manchester,birmingham uk,liverpool,leeds,bristol,cardiff"},
        {"UTC", "gmt,utc"},
        {"America/New_York", "nyc,ny,est,edt,et,eastern,us,usa,u.s.,america,united states,east coast,boston,miami,washington dc,dc,philadelphia,atlanta,charlotte,raleigh,orlando,tampa,pittsburgh,baltimore,cleveland,columbus,buffalo,connecticut,delaware,florida,georgia usa,maine,maryland,massachusetts,michigan,new hampshire,new jersey,north carolina,ohio,pennsylvania,rhode island,south carolina,vermont,virginia,west virginia,new york state,new york city,kentucky"},
        {"America/Indiana/Indianapolis", "indiana"},
        {"America/Chicago", "cst,cdt,ct,central,texas,austin,dallas,houston,san antonio,new orleans,minneapolis,milwaukee,kansas city,st louis,nashville,memphis,oklahoma city,alabama,arkansas,illinois,iowa,kansas,louisiana,minnesota,mississippi,missouri,nebraska,north dakota,oklahoma,south dakota,tennessee,wisconsin"},
        {"America/Denver", "mst,mdt,mt,colorado,montana,new mexico,utah,wyoming,salt lake city,albuquerque"},
        {"America/Boise", "idaho"},
        {"America/Phoenix", "arizona"},
        {"America/Los_Angeles", "pst,pdt,pt,pacific,sf,san francisco,la,seattle,las vegas,vegas,san diego,san jose,sacramento,portland,silicon valley,west coast,california,nevada,oregon,washington,washington state"},
        {"America/Anchorage", "alaska"},
        {"Pacific/Honolulu", "hawaii"},
        {"America/Toronto", "canada,ontario,ottawa,quebec,montreal"},
        {"America/Vancouver", "british columbia"},
        {"America/Edmonton", "alberta,calgary"},
        {"America/Winnipeg", "manitoba"},
        {"America/Regina", "saskatchewan"},
        {"America/Halifax", "nova scotia,new brunswick"},
        {"America/St_Johns", "newfoundland"},
        {"Australia/Sydney", "australia,aest,aedt,new south wales,canberra"},
        {"Australia/Melbourne", "victoria"},
        {"Australia/Brisbane", "queensland,gold coast"},
        {"Australia/Perth", "western australia"},
        {"Australia/Adelaide", "south australia"},
        {"Australia/Hobart", "tasmania"},
        {"Australia/Darwin", "northern territory"},
        {"Europe/Paris", "cet,cest,lyon,marseille,nice,bordeaux"},
        {"Europe/Berlin", "munich,frankfurt,hamburg,cologne,dusseldorf,stuttgart"},
        {"Europe/Madrid", "barcelona,valencia,seville,ibiza,mallorca"},
        {"Europe/Rome", "milan,naples,venice,florence,turin"},
        {"Europe/Zurich", "geneva,basel,bern"},
        {"Europe/Amsterdam", "rotterdam,holland,the netherlands,the hague"},
        {"Europe/Warsaw", "krakow"},
        {"Europe/Lisbon", "porto"},
        {"Europe/Dublin", "republic of ireland"},
        {"Europe/Prague", "czechia"},
        {"Europe/Kyiv", "kiev"},
        {"Europe/Moscow", "russia,st petersburg"},
        {"Europe/Istanbul", "turkiye,ankara"},
        {"Europe/Sarajevo", "bosnia"},
        {"Asia/Kolkata", "ist,india,mumbai,delhi,new delhi,bangalore,bengaluru,chennai,hyderabad,pune"},
        {"Asia/Tokyo", "jst,osaka,kyoto"},
        {"Asia/Seoul", "kst,korea,south korea,busan"},
        {"Asia/Pyongyang", "north korea"},
        {"Asia/Shanghai", "china,beijing,shenzhen,guangzhou"},
        {"Asia/Dubai", "uae,abu dhabi,emirates"},
        {"Asia/Jerusalem", "tel aviv"},
        {"Asia/Ho_Chi_Minh", "hanoi,saigon,ho chi minh city"},
        {"Asia/Makassar", "bali"},
        {"Asia/Riyadh", "mecca,jeddah"},
        {"Asia/Yangon", "burma,myanmar"},
        {"Asia/Karachi", "islamabad,lahore"},
        {"America/Sao_Paulo", "brazil,rio,rio de janeiro,brasilia"},
        {"America/Mexico_City", "mexico"},
        {"Africa/Johannesburg", "cape town,durban,pretoria"},
        {"Africa/Lagos", "abuja"},
        {"Africa/Casablanca", "marrakesh,marrakech"},
        {"Pacific/Auckland", "wellington,christchurch,nz"},
        {"Africa/Kinshasa", "congo,drc"},
        {"Africa/Abidjan", "ivory coast"},
};

// Every country, from the lists that come with the time zone database
static QHash<QString, Place> countries()
{
    const auto rows = [](const char *name) {
        QList<QStringList> out;
        QFile file(QString("/usr/share/zoneinfo/") + name);
        if (file.open(QIODevice::ReadOnly))
            for (const QByteArray &line : file.readAll().split('\n'))
                if (!line.isEmpty() && !line.startsWith('#')) out << QString::fromUtf8(line).split(u'\t');
        return out;
    };
    QHash<QString, Place> byCode, out;
    const QDateTime now = QDateTime::currentDateTime();
    for (const QStringList &row : rows("zone.tab")) {
        if (row.size() < 3) continue;
        const QTimeZone zone(row[2].toLatin1());
        if (!zone.isValid()) continue;
        Place &p = byCode[row[0]];
        if (!p.zone.isValid()) p.zone = zone;
        else p.several |= p.zone.offsetFromUtc(now) != zone.offsetFromUtc(now);
    }
    for (const QStringList &row : rows("iso3166.tab"))
        if (row.size() > 1 && byCode.contains(row[0])) out[row[1].toLower()] = byCode[row[0]];
    return out;
}

static Place placeFor(const QString &text)
{
    static const QHash<QString, Place> known = [] {
        QHash<QString, Place> all = countries();
        for (const auto &[zone, names] : Places)
            for (const QString &name : QString(names).split(u',')) all[name] = {QTimeZone(zone), all.value(name).several};
        for (const char *us : {"us", "usa", "u.s.", "america", "united states"}) all[us].several = true;
        return all;
    }();
    const QString name = text.simplified().toLower();
    if (known.contains(name)) return known[name];
    if (name.startsWith("the ")) return placeFor(name.mid(4));
    const QString id = QString(name).replace(u' ', u'_');
    for (const QByteArray &zone : QTimeZone::availableTimeZoneIds())
        if (zone.contains('/') && !zone.startsWith("Etc/") && QString::fromLatin1(zone.mid(zone.lastIndexOf('/') + 1)).compare(id, Qt::CaseInsensitive) == 0)
            return {QTimeZone(zone)};
    return {};
}

static QString title(const QString &place)
{
    if (place.simplified().size() <= 3) return place.simplified().toUpper();
    QStringList words = place.simplified().split(u' ');
    for (QString &w : words) w = w.isEmpty() ? w : w[0].toUpper() + w.mid(1).toLower();
    return words.join(u' ');
}

static QDate dayFor(const QString &text, QDate today)
{
    static const QHash<QString, QPair<int, int>> known = {{"christmas", {12, 25}}, {"xmas", {12, 25}}, {"christmas eve", {12, 24}}, {"halloween", {10, 31}},
        {"new year", {1, 1}}, {"new years", {1, 1}}, {"new year's day", {1, 1}}, {"new year's eve", {12, 31}}, {"valentine's day", {2, 14}}, {"valentines", {2, 14}}};
    const QString t = text.simplified().toLower();
    const auto next = [&](int month, int day) {
        const QDate d(today.year(), month, day);
        return d.isValid() && d < today ? d.addYears(1) : d;
    };
    if (t == "tomorrow") return today.addDays(1);
    if (known.contains(t)) return next(known[t].first, known[t].second);
    const QLocale en(QLocale::English, QLocale::UnitedKingdom);
    for (const char *f : {"yyyy-MM-dd", "d/M/yyyy", "d MMMM yyyy", "d MMM yyyy", "MMMM d yyyy", "MMM d yyyy"})
        if (const QDate d = en.toDate(title(t).remove(u','), f); d.isValid()) return d;
    for (const char *f : {"d MMMM yyyy", "d MMM yyyy", "MMMM d yyyy", "MMM d yyyy"})
        if (const QDate d = en.toDate(title(t) + " 2000", f); d.isValid()) return next(d.month(), d.day());
    for (int i = 1; i <= 7; ++i)
        if (const QString name = en.dayName(today.addDays(i).dayOfWeek()).toLower(); t == name || (t.size() == 3 && name.startsWith(t))) return today.addDays(i);
    return {};
}

std::optional<Answer> clockAnswer(const QString &text, const QDateTime &now)
{
    const QString s = text.simplified().remove(RE("[?=]+$")).trimmed();
    const QLocale en(QLocale::English, QLocale::UnitedKingdom);

    if (const auto m = re("^(?:how many )?days (until|till|to|since) (.+)$").match(s); m.hasMatch()) {
        const bool since = m.captured(1).toLower() == "since";
        QDate day = dayFor(m.captured(2), now.date());
        if (!day.isValid()) return {};
        if (since && day > now.date()) day = day.addYears(-1);
        const qint64 days = qAbs(now.date().daysTo(day));
        return Answer{s, QString("%1 day%2").arg(en.toString(days), days == 1 ? "" : "s"), "Today", en.toString(day, "ddd d MMMM yyyy")};
    }

    const auto label = [](const QString &name, const Place &p) {
        const QString city = QString::fromLatin1(p.zone.id()).section(u'/', -1).replace(u'_', u' ');
        return p.several ? title(name) + " (" + city + ")" : title(name);
    };
    const Place here{now.timeZone()};
    QDateTime moment = now;
    QString from = "Now", place;
    Place there;
    if (const auto m = re("^(?:current |what )?(?:time|now)(?: is it)? (?:in|at) (.+)$").match(s); m.hasMatch()) {
        place = m.captured(1);
    } else if (const auto m = re("^(?!what )(.+) time$").match(s); m.hasMatch()) {
        place = m.captured(1);
    } else if (const auto m = re("^(\\d{1,2})(?:[:.](\\d{2}))?\\s*(am|pm)?(?: (.+))?$").match(s); m.hasMatch()) {
        // Without am, pm or minutes, "5 in tokyo" could mean anything
        if (m.captured(4).isEmpty() || (m.captured(2).isEmpty() && m.captured(3).isEmpty())) return {};
        int hour = m.captured(1).toInt();
        const QString half = m.captured(3).toLower();
        if (!half.isEmpty() && (hour < 1 || hour > 12)) return {};
        if (half == "pm" && hour < 12) hour += 12;
        if (half == "am" && hour == 12) hour = 0;
        const QTime time(hour, m.captured(2).toInt());

        // "5pm paris in tokyo", "5pm in tokyo" from here, or "5pm paris" to here
        const auto parts = re("^(?:(.+?) )?(?:in|to) (.+)$").match(m.captured(4));
        const QString start = parts.hasMatch() ? parts.captured(1) : m.captured(4);
        place = parts.captured(2);
        const Place first = start.isEmpty() ? here : placeFor(start);
        if (!time.isValid() || !first.zone.isValid()) return {};
        moment = QDateTime(now.toTimeZone(first.zone).date(), time, first.zone);
        from = start.isEmpty() ? "Here" : label(start, first);
    } else {
        return {};
    }
    there = place.isEmpty() ? here : placeFor(place);
    if (!there.zone.isValid()) return {};
    const QDateTime result = moment.toTimeZone(there.zone);
    return Answer{s, en.toString(result, "HH:mm"), from, (place.isEmpty() ? "Here" : label(place, there)) + ", " + en.toString(result, "ddd d MMM")};
}

// --- The engine

static Unit *unitFor(const std::string &word, Prefix **prefix = nullptr)
{
    if (Unit *u = CALCULATOR->getActiveUnit(word)) return u;
    for (size_t i = 1; i < word.size(); ++i) {
        Prefix *p = CALCULATOR->getPrefix(word.substr(0, i));
        Unit *u = p ? CALCULATOR->getActiveUnit(word.substr(i)) : nullptr;
        if (!u) continue;
        if (prefix) *prefix = p;
        return u;
    }
    return nullptr;
}

static bool knownWord(const std::string &word)
{
    static const QStringList plain = {"to", "hex", "hexadecimal", "binary", "bin", "octal", "oct", "decimal", "fraction", "fractions", "mod", "percent"};
    if (plain.contains(QString::fromStdString(word).toLower()) || unitFor(word) || CALCULATOR->getActiveFunction(word)) return true;
    const Variable *v = CALCULATOR->getActiveVariable(word);
    return v && v->isKnown();
}

// "Kilometers" for km; "" for anything that isn't one plain unit
static QString caption(const QString &word)
{
    Prefix *prefix = nullptr;
    Unit *u = unitFor(word.toStdString(), &prefix);
    if (!u) return {};
    QString name = QString::fromStdString(u->isCurrency() ? u->title() : (prefix ? prefix->longName() : std::string()) + u->plural());
    if (!name.isEmpty()) name[0] = name[0].toUpper();
    return name.replace(u'_', u' ');
}

// 1234567.891 becomes 1,234,567.891
static QString grouped(QString s)
{
    auto numbers = RE("(?<![\\d.])\\d{4,}").globalMatch(s);
    QString out;
    qsizetype at = 0;
    while (numbers.hasNext()) {
        const auto m = numbers.next();
        QString digits = m.captured();
        for (qsizetype i = digits.size() - 3; i > 0; i -= 3) digits.insert(i, u',');
        out += QStringView(s).sliced(at, m.capturedStart() - at);
        out += digits;
        at = m.capturedEnd();
    }
    return out + s.sliced(at);
}

std::optional<Answer> calculate(const QString &text)
{
    const QString expression = toExpression(text);
    if (expression.isEmpty()) return {};
    if (!CALCULATOR) {
        new Calculator();
        CALCULATOR->loadExchangeRates();
        CALCULATOR->loadGlobalDefinitions();
    }
    // (\k is a variable of a sum or integral.) App names such as "1password" would otherwise turn into a product of units
    auto words = RE("\\\\\\p{L}|0x[0-9a-fA-F]+|0b[01]+|\\d[\\d.]*(?:[eE][-+]?\\d+)?|([\\p{L}_°][\\p{L}\\d_°]*)").globalMatch(expression);
    while (words.hasNext())
        if (const QString w = words.next().captured(1); !w.isEmpty() && !knownWord(w.toStdString())) return {};

    const QStringList sides = expression.split(" to ");
    const bool money = sides.size() == 2 && unitFor(sides[1].toStdString()) && unitFor(sides[1].toStdString())->isCurrency();
    EvaluationOptions eo;
    eo.parse_options.unknowns_enabled = false;
    eo.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
    PrintOptions po;
    po.use_unicode_signs = true;
    po.min_exp = 21;
    po.number_fraction_format = FRACTION_DECIMAL;
    po.interval_display = INTERVAL_DISPLAY_SIGNIFICANT_DIGITS; // 1.118034 rather than "interval(1.1180339, 1.1180340)"
    po.show_ending_zeroes = false;
    if (money || expression.contains(RE("[$£€¥]"))) {
        po.use_max_decimals = true;
        po.max_decimals = 2;
    }
    CALCULATOR->clearMessages();
    QString result = QString::fromStdString(CALCULATOR->calculateAndPrint(expression.toStdString(), 1000, eo, po)).simplified().replace(u'−', u'-').replace(" ∕ ", "/");
    for (CalculatorMessage *msg = CALCULATOR->message(); msg; msg = CALCULATOR->nextMessage())
        if (msg->type() == MESSAGE_ERROR) return {};
    if (result.isEmpty() || result.contains(RE("aborted|timed out|undefined|[\\wΣ∏∫]\\(", RE::CaseInsensitiveOption))) return {};

    if (const auto m = RE("^\"(\\d{4}-\\d\\d-\\d\\d)\"$").match(result); m.hasMatch())
        result = QLocale(QLocale::English, QLocale::UnitedKingdom).toString(QDate::fromString(m.captured(1), Qt::ISODate), "dddd d MMMM yyyy");
    else if (!sides.last().contains(re("^(hex|bin|oct)")))
        result = grouped(result);
    if (sides.size() == 1 && result == text.simplified()) return {};

    Answer a{text.simplified(), result, "Expression", "Result"};
    if (sides.size() == 2) {
        const QString from = sides[0].contains(u'/') ? QString() : caption(sides[0].section(RE("[\\s\\d.()*/+-]+"), -1)), to = caption(sides[1]);
        if (!from.isEmpty()) a.from = from;
        else if (sides[0].contains(u'$')) a.from = caption("USD");
        else if (sides[0].contains(u'£')) a.from = caption("GBP");
        else if (sides[0].contains(u'€')) a.from = caption("EUR");
        if (!to.isEmpty()) a.to = to;
    }
    return a;
}

bool refreshRates()
{
    if (!CALCULATOR || !CALCULATOR->exchangeRatesUsed() || CALCULATOR->checkExchangeRatesDate(1, false, false)) return false;
    static bool tried = false;
    if (std::exchange(tried, true)) return false;
    return CALCULATOR->fetchExchangeRates(8) && CALCULATOR->loadExchangeRates();
}
