#!/bin/sh
# Garde-fous sur le code source, lancés par ctest.
#
# 1. Un littéral Latin-1 (QLatin1String, QLatin1StringView, QLatin1Char, _L1)
#    ne doit contenir que de l'ASCII : avec un caractère accentué, la
#    comparaison échoue en silence, parce que le fichier est en UTF-8.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
BAD=$(find apps tools -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.mm' \) -not -path '*/node_modules/*' -print0 \
    | LC_ALL=C xargs -0 perl -ne 'print "$ARGV:$.: $_" if /QLatin1(String|StringView|Char)\("[^"]*[^\x00-\x7F][^"]*"\)/ || /"[^"]*[^\x00-\x7F][^"]*"_L1/; close ARGV if eof')
if [ -n "$BAD" ]; then
    echo "Littéral Latin-1 contenant un caractère non ASCII (utilisez QStringLiteral) :" >&2
    echo "$BAD" >&2
    exit 1
fi
echo "Aucun littéral Latin-1 non ASCII."
