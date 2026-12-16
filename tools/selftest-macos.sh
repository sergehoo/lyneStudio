#!/bin/sh
# Autotest complet de Lyne Studio sur macOS.
#
# Lance la vraie application en mode autotest, dans une bibliothèque
# temporaire (vos contenus réels ne sont jamais touchés), avec :
#   - deux écrans virtuels : « Lyne Sim LED » (Assemblée) et « Lyne Sim
#     Retour » (retour scène) ;
#   - le simulateur OBS (connexion et authentification WebSocket) ;
#   - un débranchement puis un rebranchement simulés de l'écran Assemblée ;
#   - un arrêt complet du programme suivi d'un redémarrage, pour vérifier que
#     le service revient à l'identique et que la reprise est proposée.
#
# Usage : tools/selftest-macos.sh [dossier-de-sortie]
#         LYNE_BUILD_DIR=build/macos-release tools/selftest-macos.sh
#
# Les simulateurs ne certifient rien : ce script prouve le comportement du
# logiciel, pas la compatibilité avec un écran, un câble ou un OBS réels.
# Pendant l'essai, macOS voit des écrans apparaître et disparaître ;
# l'affichage peut clignoter brièvement.
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${LYNE_BUILD_DIR:-$ROOT/build/macos-debug}
case "$BUILD" in /*) ;; *) BUILD="$ROOT/$BUILD" ;; esac
OUT=${1:-$ROOT/out/autotest}
case "$OUT" in /*) ;; *) OUT="$PWD/$OUT" ;; esac

# LYNE_APP : un autre binaire à essayer, par exemple celui de l'application livrée (tools/package-macos.sh).
APP="${LYNE_APP:-$BUILD/apps/studio/lyne-studio.app/Contents/MacOS/lyne-studio}"
OBS_SIM="$BUILD/tools/simulators/lyne-obs-sim"
DISPLAY_SIM="$BUILD/tools/simulators/lyne-virtual-display"
SAMPLES="$ROOT/samples"
OBS_PORT=44556
OBS_PASSWORD="autotest-$$"   # mot de passe jetable, propre à cette exécution
AUDIENCE_SCREEN="Lyne Sim LED"
STAGE_SCREEN="Lyne Sim Retour"

for binary in "$APP" "$OBS_SIM" "$DISPLAY_SIM"; do
    [ -x "$binary" ] || { echo "Binaire introuvable : $binary — compilez d'abord (cmake --build --preset macos-debug)." >&2; exit 2; }
done
[ -f "$SAMPLES/media/lyne-mire-h264-aac.mp4" ] || { echo "Échantillons absents : lancez tools/make-samples.sh." >&2; exit 2; }

export LC_ALL=en_US.UTF-8
rm -rf "$OUT"
mkdir -p "$OUT"
LOG="$OUT/autotest.log"

OBS_PID=""
AUDIENCE_PID=""
STAGE_PID=""
cleanup() {
    for pid in "$OBS_PID" "$AUDIENCE_PID" "$STAGE_PID"; do
        [ -n "$pid" ] && kill "$pid" 2>/dev/null
    done
}
trap cleanup EXIT INT TERM

start_audience_display() {
    "$DISPLAY_SIM" --name "$AUDIENCE_SCREEN" --width 1920 --height 1080 --hz 60 --serial 1 >> "$OUT/ecrans-virtuels.log" 2>&1 &
    AUDIENCE_PID=$!
}

"$OBS_SIM" --port "$OBS_PORT" --password "$OBS_PASSWORD" > "$OUT/obs-sim.log" 2>&1 &
OBS_PID=$!
start_audience_display
"$DISPLAY_SIM" --name "$STAGE_SCREEN" --width 1280 --height 720 --hz 60 --serial 2 >> "$OUT/ecrans-virtuels.log" 2>&1 &
STAGE_PID=$!
sleep 4   # le système installe les écrans virtuels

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

# --- Scénario principal ---------------------------------------------------------
"$APP" --selftest "$OUT" --selftest-samples "$SAMPLES" \
    --selftest-screen "$AUDIENCE_SCREEN" --selftest-stage-screen "$STAGE_SCREEN" \
    --selftest-hotplug 40 \
    --selftest-obs-port "$OBS_PORT" --selftest-obs-password "$OBS_PASSWORD" \
    > "$LOG" 2>&1 &
APP_PID=$!

# Attend qu'une ligne apparaisse dans le journal de l'autotest (pas de 0,5 s).
wait_for() {
    pattern=$1
    tries=$2
    while [ "$tries" -gt 0 ]; do
        grep -q "$pattern" "$LOG" 2>/dev/null && return 0
        kill -0 "$APP_PID" 2>/dev/null || return 1
        sleep 0.5
        tries=$((tries - 1))
    done
    return 1
}

if wait_for "HOTPLUG: sortie ouverte" 400; then
    sleep 2
    echo "→ débranchement simulé de « $AUDIENCE_SCREEN »"
    kill "$AUDIENCE_PID" 2>/dev/null
    wait "$AUDIENCE_PID" 2>/dev/null
    AUDIENCE_PID=""
    if wait_for "HOTPLUG: perte détectée" 60; then
        sleep 3
        echo "→ rebranchement simulé de « $AUDIENCE_SCREEN »"
        start_audience_display
    fi
fi

wait "$APP_PID"
STATUS_MAIN=$?

# --- Arrêt puis redémarrage réels du programme -------------------------------------
RESTART="$OUT/redemarrage"
mkdir -p "$RESTART"
# La préparation se termine par un arrêt brutal (le programme se tue, comme en cas de panne) : son
# code de sortie est donc celui d'un processus tué ; on juge la phase sur son propre compte rendu.
"$APP" --selftest "$RESTART" --selftest-samples "$SAMPLES" --selftest-phase prepare > "$RESTART/prepare.log" 2>&1
STATUS_PREPARE=$?
if grep -q "ARRÊT BRUTAL" "$RESTART/prepare.log"; then
    if grep -qE "essais, 0 échec" "$RESTART/prepare.log"; then STATUS_PREPARE=0; else STATUS_PREPARE=1; fi
fi
"$APP" --selftest "$RESTART" --selftest-phase reopen > "$RESTART/reopen.log" 2>&1
STATUS_REOPEN=$?
# La phase « reopen » se termine par une fermeture normale : à la relance, le déroulé et la position sont là.
"$APP" --selftest "$RESTART" --selftest-phase reopen-closed > "$RESTART/reopen-closed.log" 2>&1
STATUS_REOPEN_CLOSED=$?

# --- Parcours de la régie par de vrais clics, dans sa propre bibliothèque --------------
# Pendant cette phase, la fenêtre d'essai écarte la souris et le clavier réels : seuls comptent
# les clics du parcours.
INTERFACE="$OUT/interface"
rm -rf "$INTERFACE"
mkdir -p "$INTERFACE"
"$APP" --selftest "$INTERFACE" --selftest-samples "$SAMPLES" --selftest-phase interface > "$INTERFACE/interface.log" 2>&1
STATUS_INTERFACE=$?

echo
grep -hE "^\[(OK|ÉCHEC|NON ESSAYÉ)\]|essais," "$LOG" "$RESTART/prepare.log" "$RESTART/reopen.log" "$RESTART/reopen-closed.log" "$INTERFACE/interface.log"
echo "Captures et rapports : $OUT"

[ "$STATUS_MAIN" -eq 0 ] && [ "$STATUS_PREPARE" -eq 0 ] && [ "$STATUS_REOPEN" -eq 0 ] && [ "$STATUS_REOPEN_CLOSED" -eq 0 ] && [ "$STATUS_INTERFACE" -eq 0 ]
