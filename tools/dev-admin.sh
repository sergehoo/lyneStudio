#!/bin/sh
# Lyne Admin en local : base PostgreSQL de développement, API et interface web,
# le tout sur ce poste seulement (127.0.0.1).
#
#   tools/dev-admin.sh          base de développement « lyne », telle qu'elle est
#   tools/dev-admin.sh --demo   base jetable « lyne_demo », recréée à chaque lancement
#                               avec des données de démonstration
#   tools/dev-admin.sh --reprise  la base « lyne_demo » telle qu'elle a été laissée : rien n'est
#                               recréé ; comptes, mot de passe, postes reliés et médias restent
#                               ceux du dernier --demo (à utiliser après un arrêt)
#   … --compilee                sert la version compilée de l'interface (celle qui serait
#                               déployée) au lieu du serveur de développement
#
# Avec --demo, les comptes de démonstration et leur mot de passe (tiré au
# hasard à chaque lancement) sont écrits dans build/demo-comptes.txt, lisible
# par votre seul compte. Ctrl+C arrête l'interface et l'API.
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
API="$ROOT/services/api"
PYTHON="$API/.venv/bin/python"
ADMIN="$ROOT/apps/admin"
API_PORT=${LYNE_API_PORT:-8010}
ADMIN_PORT=${LYNE_ADMIN_PORT:-5174}
DEMO=0
RESUME=0
BUILT=0
for argument in "$@"; do
    case "$argument" in
        --demo) DEMO=1 ;;
        --reprise) RESUME=1 ;;
        --compilee) BUILT=1 ;;
        *) echo "Option inconnue : $argument" >&2; exit 2 ;;
    esac
done

[ "$DEMO$RESUME" != 11 ] || { echo "--demo recrée la base de démonstration, --reprise la garde : choisissez l'un ou l'autre." >&2; exit 2; }
[ -x "$PYTHON" ] || { echo "Environnement Python de l'API absent : voir services/api/README.md" >&2; exit 2; }
[ -d "$ADMIN/node_modules" ] || { echo "Dépendances de l'interface absentes : cd apps/admin && pnpm install" >&2; exit 2; }
mkdir -p "$ROOT/build"

STARTED_PG=0
if ! "$ROOT/tools/dev-postgres.sh" status >/dev/null 2>&1; then
    "$ROOT/tools/dev-postgres.sh" start >/dev/null
    STARTED_PG=1
fi

SERVER_PID=""
cleanup() {
    [ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null && wait "$SERVER_PID" 2>/dev/null || true
    [ "$STARTED_PG" = 1 ] && "$ROOT/tools/dev-postgres.sh" stop >/dev/null || true
}
trap cleanup EXIT INT TERM

export LC_ALL=en_US.UTF-8
export LYNE_DEBUG=1
cd "$API"

if [ "$DEMO" = 1 ]; then
    export LYNE_DB_NAME=lyne_demo
    export LYNE_MEDIA_ROOT="$ROOT/build/demo-medias"
    rm -rf "$LYNE_MEDIA_ROOT"
    "$ROOT/tools/dev-postgres.sh" psql -d postgres -q -c "DROP DATABASE IF EXISTS lyne_demo" -c "CREATE DATABASE lyne_demo" >/dev/null
    "$PYTHON" manage.py migrate --noinput >/dev/null
    LYNE_DEMO_PASSWORD=$(LC_ALL=C tr -dc 'A-Za-z0-9' < /dev/urandom | head -c 20)
    export LYNE_DEMO_PASSWORD
    "$PYTHON" manage.py seed_demo --password-env LYNE_DEMO_PASSWORD
    NOTE="$ROOT/build/demo-comptes.txt"
    ( umask 077; cat > "$NOTE" <<NOTE_END
Comptes de DÉMONSTRATION de Lyne Admin — base jetable « lyne_demo », recréée à chaque lancement.
Ne servent que sur ce poste, en développement.

Interface : http://127.0.0.1:$ADMIN_PORT
Mot de passe commun : $LYNE_DEMO_PASSWORD

  proprietaire@demo.exemple   Propriétaire
  admin@demo.exemple          Administrateur
  editeur@demo.exemple        Éditeur
  operateur@demo.exemple      Opérateur
  lecteur@demo.exemple        Lecteur
  ailleurs@demo.exemple       Propriétaire d'une autre organisation
NOTE_END
    )
    unset LYNE_DEMO_PASSWORD
    echo "Comptes de démonstration : $NOTE"
elif [ "$RESUME" = 1 ]; then
    # Reprise : la base et ses médias sont servis tels quels, rien n'est effacé ni recréé.
    export LYNE_DB_NAME=lyne_demo
    export LYNE_MEDIA_ROOT="$ROOT/build/demo-medias"
    "$ROOT/tools/dev-postgres.sh" psql -d postgres -tAc "SELECT 1 FROM pg_database WHERE datname = 'lyne_demo'" | grep -q 1 \
        || { echo "Aucune base de démonstration à reprendre : lancez d'abord tools/dev-admin.sh --demo." >&2; exit 1; }
    "$PYTHON" manage.py migrate --check >/dev/null 2>&1 \
        || { echo "La base de démonstration ne correspond plus au code de l'API (migrations en attente) : elle n'est pas modifiée. Recréez-la avec --demo." >&2; exit 1; }
    echo "Démonstration reprise telle quelle — comptes inchangés : $ROOT/build/demo-comptes.txt"
else
    "$PYTHON" manage.py migrate --noinput >/dev/null
fi

"$PYTHON" manage.py runserver "127.0.0.1:$API_PORT" --noreload > "$ROOT/build/dev-admin-api.log" 2>&1 &
SERVER_PID=$!
READY=0
for _ in $(seq 1 50); do
    if curl -s -o /dev/null "http://127.0.0.1:$API_PORT/api/v1/auth/csrf"; then READY=1; break; fi
    sleep 0.2
done
[ "$READY" = 1 ] || { echo "L'API n'a pas démarré : voir build/dev-admin-api.log" >&2; exit 1; }

echo "API : http://127.0.0.1:$API_PORT — interface : http://127.0.0.1:$ADMIN_PORT"
cd "$ADMIN"
export LYNE_API_PROXY="http://127.0.0.1:$API_PORT" LYNE_ADMIN_PORT="$ADMIN_PORT"
if [ "$BUILT" = 1 ]; then
    pnpm -s build
    pnpm -s preview
else
    pnpm -s dev
fi
