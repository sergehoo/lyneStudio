#!/bin/sh
# Bout en bout de Lyne Admin : le client de l'interface, tel qu'elle l'utilise,
# contre la vraie API (Django + PostgreSQL) sur ce poste, rôle par rôle.
#
#   tools/admin-e2e.sh
#
# Base jetable « lyne_admin_e2e » (supprimée à la fin), données de
# démonstration, mot de passe tiré au hasard et jamais affiché ni écrit.
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
API="$ROOT/services/api"
PYTHON="$API/.venv/bin/python"
ADMIN="$ROOT/apps/admin"
OUT=${1:-$ROOT/out/admin-e2e}

[ -x "$PYTHON" ] || { echo "Environnement Python de l'API absent : voir services/api/README.md" >&2; exit 2; }
[ -d "$ADMIN/node_modules" ] || { echo "Dépendances de l'interface absentes : cd apps/admin && pnpm install" >&2; exit 2; }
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
    "$ROOT/tools/dev-postgres.sh" psql -d postgres -q -c "DROP DATABASE IF EXISTS lyne_admin_e2e" >/dev/null 2>&1 || true
    [ "$STARTED_PG" = 1 ] && "$ROOT/tools/dev-postgres.sh" stop >/dev/null || true
}
trap cleanup EXIT INT TERM

"$ROOT/tools/dev-postgres.sh" psql -d postgres -q -c "DROP DATABASE IF EXISTS lyne_admin_e2e" -c "CREATE DATABASE lyne_admin_e2e" >/dev/null

export LC_ALL=en_US.UTF-8
export LYNE_DEBUG=1
export LYNE_DB_NAME=lyne_admin_e2e
export LYNE_MEDIA_ROOT="$OUT/medias"
rm -rf "$LYNE_MEDIA_ROOT"
LYNE_E2E_PASSWORD=$(LC_ALL=C tr -dc 'A-Za-z0-9' < /dev/urandom | head -c 28)
export LYNE_E2E_PASSWORD

cd "$API"
"$PYTHON" manage.py migrate --noinput > "$OUT/migrate.log" 2>&1
"$PYTHON" manage.py seed_demo --password-env LYNE_E2E_PASSWORD > "$OUT/demo.log" 2>&1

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
cd "$ADMIN"
pnpm -s e2e > "$OUT/essai.log" 2>&1 || STATUS=$?
grep -E "^(✔|✖|ℹ (tests|pass|fail|skipped))|not ok|AssertionError" "$OUT/essai.log" || true

if grep -q "Internal Server Error\|Traceback" "$OUT/serveur.log"; then
    echo "ÉCHEC : le serveur a rencontré une erreur interne pendant l'essai (voir $OUT/serveur.log)." >&2
    STATUS=1
fi
echo "Journaux : $OUT"
exit $STATUS
