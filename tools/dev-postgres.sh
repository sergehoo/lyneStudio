#!/bin/sh
# Base PostgreSQL de DÉVELOPPEMENT pour l'API Lyne, privée à ce dépôt.
#
#   tools/dev-postgres.sh start | stop | status | psql
#
# - données dans build/pg/ (ignoré par git) : rien n'est installé ni modifié
#   dans le PostgreSQL du système, aucun service n'est enregistré ;
# - aucune écoute réseau : la base n'est joignable que par une socket Unix
#   placée dans un dossier réservé à votre compte ;
# - à ne pas utiliser en production.
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PG=${LYNE_PG_HOME:-$ROOT/build/pg}
DATA=$PG/data
RUN=$PG/run
PORT=${LYNE_DB_PORT:-54329}
BIN=${LYNE_PG_BIN:-}
if [ -z "$BIN" ]; then
    for candidate in /opt/homebrew/opt/postgresql@16/bin /opt/homebrew/bin /usr/local/bin /usr/lib/postgresql/16/bin; do
        if [ -x "$candidate/initdb" ]; then BIN=$candidate; break; fi
    done
fi
[ -n "$BIN" ] || { echo "PostgreSQL introuvable : installez-le ou indiquez LYNE_PG_BIN." >&2; exit 1; }

case "${1:-status}" in
start)
    mkdir -p "$RUN"
    chmod 700 "$PG" "$RUN"
    if [ ! -f "$DATA/PG_VERSION" ]; then
        "$BIN/initdb" -D "$DATA" -U lyne --auth=trust -E UTF8 --locale=C >/dev/null
    fi
    if ! "$BIN/pg_ctl" -D "$DATA" status >/dev/null 2>&1; then
        "$BIN/pg_ctl" -D "$DATA" -l "$PG/postgres.log" -w \
            -o "-c listen_addresses='' -c unix_socket_directories='$RUN' -c unix_socket_permissions=0700 -p $PORT" start >/dev/null
    fi
    "$BIN/psql" -h "$RUN" -p "$PORT" -U lyne -d postgres -tAc "SELECT 1 FROM pg_database WHERE datname = 'lyne'" | grep -q 1 \
        || "$BIN/createdb" -h "$RUN" -p "$PORT" -U lyne lyne
    echo "PostgreSQL de développement démarré (socket : $RUN, port $PORT, base « lyne »)."
    ;;
stop)
    if "$BIN/pg_ctl" -D "$DATA" status >/dev/null 2>&1; then
        "$BIN/pg_ctl" -D "$DATA" -m fast -w stop >/dev/null
        echo "PostgreSQL de développement arrêté."
    else
        echo "PostgreSQL de développement déjà arrêté."
    fi
    ;;
status)
    if [ -f "$DATA/PG_VERSION" ] && "$BIN/pg_ctl" -D "$DATA" status >/dev/null 2>&1; then
        echo "en marche (socket : $RUN, port $PORT)"
    else
        echo "arrêté"
        exit 3
    fi
    ;;
psql)
    shift
    exec "$BIN/psql" -h "$RUN" -p "$PORT" -U lyne -d lyne "$@"
    ;;
*)
    echo "Usage : $0 start | stop | status | psql" >&2
    exit 2
    ;;
esac
