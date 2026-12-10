#!/bin/sh
# Bout en bout de la synchronisation : deux postes du moteur de Lyne Studio
# contre la vraie API Lyne Admin (Django + PostgreSQL), sur ce poste.
#
#   tools/sync-e2e.sh
#   LYNE_BUILD_DIR=build/macos-release tools/sync-e2e.sh
#
# Le script travaille dans une base jetable (« lyne_e2e », supprimée à la
# fin) de la grappe PostgreSQL de développement, avec un compte d'essai au
# mot de passe tiré au hasard, jamais affiché ni écrit sur le disque. Le
# serveur n'écoute que sur ce poste (127.0.0.1). Rien ne touche à la base de
# développement « lyne ».
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${LYNE_BUILD_DIR:-$ROOT/build/macos-debug}
TEST="$BUILD/apps/studio/tests/tst_cloud_e2e"
API="$ROOT/services/api"
PYTHON="$API/.venv/bin/python"
OUT=${1:-$ROOT/out/sync-e2e}

# Chemins absolus : le script change de dossier courant plus bas.
case "$BUILD" in /*) ;; *) BUILD="$PWD/$BUILD" ;; esac
TEST="$BUILD/apps/studio/tests/tst_cloud_e2e"
[ -x "$TEST" ] || { echo "Essai non compilé : $TEST (cmake --build --preset macos-debug)" >&2; exit 2; }
[ -x "$PYTHON" ] || { echo "Environnement Python de l'API absent : voir services/api/README.md" >&2; exit 2; }
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)

STARTED_PG=0
if ! "$ROOT/tools/dev-postgres.sh" status >/dev/null 2>&1; then
    "$ROOT/tools/dev-postgres.sh" start >/dev/null
    STARTED_PG=1
fi

SERVER_PID=""
cleanup() {
    [ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null && wait "$SERVER_PID" 2>/dev/null || true
    "$ROOT/tools/dev-postgres.sh" psql -d postgres -q -c "DROP DATABASE IF EXISTS lyne_e2e" >/dev/null 2>&1 || true
    [ "$STARTED_PG" = 1 ] && "$ROOT/tools/dev-postgres.sh" stop >/dev/null || true
}
trap cleanup EXIT INT TERM

"$ROOT/tools/dev-postgres.sh" psql -d postgres -q -c "DROP DATABASE IF EXISTS lyne_e2e" -c "CREATE DATABASE lyne_e2e" >/dev/null

export LC_ALL=en_US.UTF-8
export LYNE_DEBUG=1
export LYNE_DB_NAME=lyne_e2e
export LYNE_MEDIA_ROOT="$OUT/medias"
export LYNE_E2E_EMAIL="essai-$(date +%s)@exemple.org"
LYNE_E2E_PASSWORD=$(LC_ALL=C tr -dc 'A-Za-z0-9' < /dev/urandom | head -c 28)
export LYNE_E2E_PASSWORD

cd "$API"
"$PYTHON" manage.py migrate --noinput > "$OUT/migrate.log" 2>&1
"$PYTHON" manage.py create_account "$LYNE_E2E_EMAIL" --name "Compte d'essai" --password-env LYNE_E2E_PASSWORD > "$OUT/compte.log" 2>&1

# Un port libre sur ce poste.
PORT=$("$PYTHON" -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1]); s.close()')
"$PYTHON" manage.py runserver "127.0.0.1:$PORT" --noreload > "$OUT/serveur.log" 2>&1 &
SERVER_PID=$!

READY=0
for _ in $(seq 1 50); do
    if curl -s -o /dev/null "http://127.0.0.1:$PORT/api/v1/auth/csrf"; then READY=1; break; fi
    sleep 0.2
done
[ "$READY" = 1 ] || { echo "Le serveur de l'API n'a pas démarré : voir $OUT/serveur.log" >&2; exit 1; }

export LYNE_E2E_API_URL="http://127.0.0.1:$PORT"
STATUS=0
QT_QPA_PLATFORM=offscreen "$TEST" > "$OUT/essai.log" 2>&1 || STATUS=$?
grep -E "^(PASS|FAIL|SKIP|XFAIL|Totals|QINFO|QWARN)|Loc:|Actual|Expected" "$OUT/essai.log" || true

# La vraie application, par son écran « Lyne Admin » : inscription, publication, révision, retrait.
# Écran allumé pendant l'essai : écran en veille, macOS ne livre aucune image
# vidéo décodée et les essais vidéo échouent à tort (constaté le 10 décembre
# 2026). « caffeinate » empêche l'écran de s'éteindre tant que ce script tourne
# et le rallume ; il ne déverrouille rien. L'autotest fait de même de son côté.
if command -v caffeinate >/dev/null 2>&1; then
    # D'abord le maintien, ensuite le rallumage : dans l'ordre inverse, l'écran se
    # rendort dans l'intervalle (constaté).
    caffeinate -d -w $$ >/dev/null 2>&1 &
    sleep 1
    caffeinate -u -t 5 >/dev/null 2>&1 || true
fi
APP="$BUILD/apps/studio/lyne-studio.app/Contents/MacOS/lyne-studio"
if [ -x "$APP" ] && [ "$STATUS" = 0 ] && [ "${LYNE_E2E_SKIP_APP:-0}" != 1 ]; then
    rm -rf "$OUT/application"
    "$APP" --selftest "$OUT/application" --selftest-samples "$ROOT/samples" --selftest-phase cloud \
        --selftest-api-url "$LYNE_E2E_API_URL" --selftest-api-email "$LYNE_E2E_EMAIL" > "$OUT/application.log" 2>&1 || STATUS=$?
    grep -E "^\[(OK|ÉCHEC|NON ESSAYÉ)\]|essais, " "$OUT/application.log" || true
fi

# Aucune erreur interne ne doit avoir eu lieu côté serveur pendant l'essai.
if grep -q "Internal Server Error\|Traceback" "$OUT/serveur.log"; then
    echo "ÉCHEC : le serveur a rencontré une erreur interne pendant l'essai (voir $OUT/serveur.log)." >&2
    STATUS=1
fi
echo "Journaux : $OUT"
exit $STATUS
