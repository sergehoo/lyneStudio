#!/bin/sh
# Autotest complet de la Phase 0 sur macOS.
#
# Lance la vraie application Lyne Studio en mode autotest, avec :
#   - le simulateur OBS (connexion et authentification WebSocket) ;
#   - un écran virtuel « Lyne Sim LED » servant d'écran de sortie ;
#   - un débranchement puis un rebranchement simulés de cet écran.
#
# Usage : tools/selftest-macos.sh [dossier-de-sortie]
#         LYNE_BUILD_DIR=build/macos-release tools/selftest-macos.sh
#
# Les simulateurs ne certifient rien : ce script prouve le comportement du
# logiciel, pas la compatibilité avec un écran, un câble ou un OBS réels.
# Pendant l'essai, macOS voit un second écran apparaître et disparaître ;
# l'affichage peut clignoter brièvement.
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${LYNE_BUILD_DIR:-$ROOT/build/macos-debug}
case "$BUILD" in /*) ;; *) BUILD="$ROOT/$BUILD" ;; esac
OUT=${1:-$ROOT/out/autotest}
case "$OUT" in /*) ;; *) OUT="$PWD/$OUT" ;; esac

APP="$BUILD/apps/studio/lyne-studio.app/Contents/MacOS/lyne-studio"
OBS_SIM="$BUILD/tools/simulators/lyne-obs-sim"
DISPLAY_SIM="$BUILD/tools/simulators/lyne-virtual-display"
SAMPLES="$ROOT/samples/media"
OBS_PORT=44556
OBS_PASSWORD="autotest-$$"   # mot de passe jetable, propre à cette exécution
SCREEN_NAME="Lyne Sim LED"

for binary in "$APP" "$OBS_SIM" "$DISPLAY_SIM"; do
    [ -x "$binary" ] || { echo "Binaire introuvable : $binary — compilez d'abord (cmake --build --preset macos-debug)." >&2; exit 2; }
done
[ -f "$SAMPLES/lyne-mire-h264-aac.mp4" ] || { echo "Échantillons absents : lancez tools/make-samples.sh." >&2; exit 2; }

export LC_ALL=en_US.UTF-8
rm -rf "$OUT"
mkdir -p "$OUT"
LOG="$OUT/autotest.log"

OBS_PID=""
DISPLAY_PID=""
cleanup() {
    [ -n "$OBS_PID" ] && kill "$OBS_PID" 2>/dev/null
    [ -n "$DISPLAY_PID" ] && kill "$DISPLAY_PID" 2>/dev/null
}
trap cleanup EXIT INT TERM

start_display() {
    "$DISPLAY_SIM" --name "$SCREEN_NAME" --width 1920 --height 1080 --hz 60 >> "$OUT/ecran-virtuel.log" 2>&1 &
    DISPLAY_PID=$!
}

"$OBS_SIM" --port "$OBS_PORT" --password "$OBS_PASSWORD" > "$OUT/obs-sim.log" 2>&1 &
OBS_PID=$!
start_display
sleep 3   # le système installe l'écran virtuel

"$APP" --selftest "$OUT" \
    --selftest-screen "Lyne Sim" --selftest-fullscreen --selftest-hotplug 40 \
    --selftest-obs-port "$OBS_PORT" --selftest-obs-password "$OBS_PASSWORD" \
    --selftest-media "$SAMPLES/lyne-mire-h264-aac.mp4" \
    --selftest-media "$SAMPLES/lyne-mire-hevc-aac.mp4" \
    --selftest-media "$SAMPLES/lyne-mire-prores.mov" \
    --selftest-media "$SAMPLES/lyne-mire-mpeg2.mpg" \
    --selftest-media "$SAMPLES/lyne-la-440.m4a" \
    --selftest-media "$SAMPLES/lyne-la-440.mp3" \
    --selftest-media "$SAMPLES/lyne-mire.png" \
    --selftest-reject "$SAMPLES/lyne-corrompu.mp4" \
    --selftest-reject "$SAMPLES/lyne-mire-vp9-opus.webm" \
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

if wait_for "HOTPLUG: sortie ouverte" 300; then
    sleep 2
    echo "→ débranchement simulé de « $SCREEN_NAME »"
    kill "$DISPLAY_PID" 2>/dev/null
    wait "$DISPLAY_PID" 2>/dev/null
    DISPLAY_PID=""
    if wait_for "HOTPLUG: perte détectée" 60; then
        sleep 3
        echo "→ rebranchement simulé de « $SCREEN_NAME »"
        start_display
    fi
fi

wait "$APP_PID"
STATUS=$?

echo
grep -E "^\[(OK|ÉCHEC)\]|essais," "$LOG"
echo "Captures et rapport : $OUT"
exit "$STATUS"
