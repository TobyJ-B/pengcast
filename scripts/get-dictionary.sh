#!/bin/sh
# Downloads Open English WordNet 2025 (CC BY 4.0) for the Define Word command, about 10 MB.
set -eu
dest="${XDG_DATA_HOME:-$HOME/.local/share}/launcher/dictionary"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fL --max-time 300 -o "$tmp/wordnet.zip" https://en-word.net/static/english-wordnet-2025.zip
mkdir -p "$dest"
unzip -q -o -j "$tmp/wordnet.zip" '*/index.noun' '*/index.verb' '*/index.adj' '*/index.adv' '*/data.*' '*.exc' -d "$dest"
echo "Dictionary installed in $dest"
