#!/bin/bash
# Mesure la recherche biblique de Lyne Studio sur le corpus de référence et publie le résultat dans
# docs/performance/bible-recherche.md (et .json). Le corpus est régénéré à l'identique par
# tools/make-bible-corpus.py ; la mesure utilise la compilation de publication.
#
# Usage : tools/bible-bench.sh            (après cmake --build --preset macos-release)
set -euo pipefail
export LC_ALL=en_US.UTF-8
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD:-$ROOT/build/macos-release}"
CORPUS="$ROOT/build/bible-corpus"
BENCH="$BUILD/apps/studio/bench/lyne-bible-bench"

if [ ! -x "$BENCH" ]; then
    echo "Programme de mesure introuvable : $BENCH (cmake --build --preset macos-release)" >&2
    exit 2
fi
python3 -I "$ROOT/tools/make-bible-corpus.py" --out "$CORPUS"
"$BENCH" --corpus "$CORPUS" --report "$ROOT/docs/performance/bible-recherche"
