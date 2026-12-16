#!/bin/sh
# Lyne Studio livrable sur macOS : une application autonome (« Lyne Studio.app ») et son image disque (.dmg), qui ne
# dépendent ni de Homebrew ni de ~/Library/Caches. Qt (bibliothèques, greffons, modules QML), FFmpeg et libsrt
# (réception SRT), OpenSSL (pour libsrt) et MediaMTX (passerelle de Lyne Broadcast) sont copiés dans l'application,
# avec leurs licences. Signature « ad hoc » seulement : la signature Developer ID et la notarisation d'Apple viendront
# avec le compte de l'éditeur (phase B).
#
# Limite connue : l'application démarre sur la version de macOS pour laquelle Qt et ses dépendances ont été compilés
# (Homebrew compile pour le système du poste). Pour viser des macOS plus anciens et les Mac Intel, il faut le Qt de
# l'installateur officiel (phase B, D4). Le script l'écrit dans le rapport.
#
# Usage : tools/package-macos.sh            → build/dist/Lyne Studio.app et build/dist/Lyne-Studio-<version>-macOS-<arch>.dmg
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${LYNE_RELEASE_DIR:-$ROOT/build/macos-release}
DIST=$ROOT/build/dist
DEPS=${LYNE_MEDIA_DEPS:-$HOME/Library/Caches/LyneStudio/media-deps}
VERSION=$(sed -n 's/^ *VERSION \([0-9][0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt" | head -1)
ARCH=$(uname -m)
APP="$DIST/Lyne Studio.app"
DMG="$DIST/Lyne-Studio-$VERSION-macOS-$ARCH.dmg"

# --- Préalables ---------------------------------------------------------------------------------------------------
free_kb=$(df -k "$ROOT" | awk 'NR==2 { print $4 }')
if [ "$free_kb" -lt 3000000 ]; then
    echo "Moins de 3 Go libres sur le disque : rien n'est fait (libérez de la place)." >&2
    exit 1
fi
command -v macdeployqt >/dev/null || { echo "macdeployqt introuvable (Qt)." >&2; exit 1; }
[ -x "$DEPS/mediamtx/mediamtx" ] || { echo "MediaMTX absent : lancez tools/fetch-mediamtx.sh." >&2; exit 1; }
[ -f "$DEPS/prefix/lib/libavformat.dylib" ] || { echo "FFmpeg (LGPL) absent : lancez tools/build-media-deps.sh." >&2; exit 1; }

echo "== Compilation de publication"
cmake --build --preset macos-release >/dev/null

echo "== Application : $APP"
rm -rf "$DIST"
mkdir -p "$DIST"
ditto "$BUILD/apps/studio/lyne-studio.app" "$APP"

# MediaMTX : Lyne le cherche d'abord dans ses ressources (BroadcastGateway::defaultBinary).
mkdir -p "$APP/Contents/Resources/mediamtx"
cp "$DEPS/mediamtx/mediamtx" "$DEPS/mediamtx/LICENSE" "$APP/Contents/Resources/mediamtx/"
chmod 755 "$APP/Contents/Resources/mediamtx/mediamtx"

# Qt (bibliothèques, greffons, modules QML) et les bibliothèques liées (FFmpeg, libsrt, OpenSSL), copiées et
# réadressées dans l'application.
macdeployqt "$APP" -qmldir="$ROOT/apps/studio/qml" -libpath="$DEPS/prefix/lib" -always-overwrite >"$DIST/macdeployqt.log" 2>&1 \
    || { echo "macdeployqt a échoué (voir $DIST/macdeployqt.log)." >&2; exit 1; }

# macdeployqt copie tout le dossier QtQuick : on ne garde que ce que Lyne importe (QtQuick, Controls en style Basic,
# Layouts, Dialogs, Effects, QtMultimedia), plus les styles macOS et Fusion pour les boîtes de dialogue de Qt.
# Timeline est sous GPL seulement : exclu par la décision 0002 (vérifié plus bas).
QML="$APP/Contents/Resources/qml"
for module in QtQuick/Timeline QtQuick/VectorImage QtQuick/Particles QtQuick/LocalStorage QtQuick/Shapes/DesignHelpers \
              QtQml/DesignSupport QtQml/XmlListModel Qt/labs/folderlistmodel QtQuick/Controls/designer \
              QtQuick/Controls/Material QtQuick/Controls/Universal QtQuick/Controls/Imagine QtQuick/Controls/iOS \
              QtQuick/Controls/FluentWinUI3; do
    rm -rf "$QML/$module"
done
for plugin in libqtquicktimelineplugin libqtquicktimelineblendtreesplugin libqquickvectorimageplugin \
              libqquickvectorimagehelpersplugin libparticlesplugin libqmllocalstorageplugin libqtquickshapesdesignhelpersplugin \
              libqmldesignsupportplugin libqmlxmllistmodelplugin libqmlfolderlistmodelplugin \
              libqtquickcontrols2materialstyleplugin libqtquickcontrols2materialstyleimplplugin \
              libqtquickcontrols2universalstyleplugin libqtquickcontrols2universalstyleimplplugin \
              libqtquickcontrols2imaginestyleplugin libqtquickcontrols2imaginestyleimplplugin \
              libqtquickcontrols2iosstyleplugin libqtquickcontrols2iosstyleimplplugin \
              libqtquickcontrols2fluentwinui3styleplugin libqtquickcontrols2fluentwinui3styleimplplugin; do
    rm -f "$APP/Contents/PlugIns/quick/$plugin.dylib"
done
# Lyne n'affiche pas de SVG : les greffons SVG (qui réclament QtSvg, non livré) sont retirés.
rm -f "$APP/Contents/PlugIns/imageformats/libqsvg.dylib" "$APP/Contents/PlugIns/iconengines/libqsvgicon.dylib"
# Garde-fou de licence : aucun composant sous GPL seulement (Qt Quick Timeline, Qt Quick 3D) dans l'application.
gpl=$(find "$APP" \( -iname "*timeline*" -o -iname "*quick3d*" \) | head -5)
if [ -n "$gpl" ]; then
    echo "Composant sous GPL dans l'application (décision 0002) :" >&2
    echo "$gpl" >&2
    exit 1
fi

# --- Licences ------------------------------------------------------------------------------------------------------
LIC="$APP/Contents/Resources/licences"
mkdir -p "$LIC"
cp "$DEPS/src/ffmpeg/COPYING.LGPLv2.1" "$LIC/LGPL-2.1.txt"
cp "$DEPS/src/ffmpeg/COPYING.LGPLv3" "$LIC/LGPL-3.0.txt"
cp "$DEPS/src/ffmpeg/COPYING.GPLv3" "$LIC/GPL-3.0.txt"   # la LGPL 3 s'y réfère
cp "$DEPS/src/srt/LICENSE" "$LIC/libsrt-MPL-2.0.txt"
cp "$DEPS/mediamtx/LICENSE" "$LIC/MediaMTX-MIT.txt"
OPENSSL_LICENSE=$(ls /opt/homebrew/Cellar/openssl@*/*/LICENSE.txt 2>/dev/null | tail -1 || true)
[ -n "$OPENSSL_LICENSE" ] && cp "$OPENSSL_LICENSE" "$LIC/OpenSSL-Apache-2.0.txt"
QT_VERSION=$(ls /opt/homebrew/Cellar/qtbase 2>/dev/null | tail -1)
FFMPEG_VERSION=$(cat "$DEPS/src/ffmpeg/VERSION" 2>/dev/null || cat "$DEPS/src/ffmpeg/RELEASE" 2>/dev/null || echo "?")
MEDIAMTX_VERSION=$(ls "$DEPS/mediamtx" | grep '^v' | head -1)
cat >"$LIC/LISEZ-MOI.txt" <<EOF
Lyne Studio $VERSION — composants tiers livrés avec l'application

Qt $QT_VERSION (The Qt Company) — LGPL 3.0 (LGPL-3.0.txt, GPL-3.0.txt). Bibliothèques dynamiques dans
  Contents/Frameworks et Contents/PlugIns : vous pouvez les remplacer par une version modifiée. Sources : https://download.qt.io
FFmpeg $FFMPEG_VERSION — LGPL 2.1 ou ultérieure (LGPL-2.1.txt), construit sans composant GPL ni « nonfree »
  (options dans tools/build-media-deps.sh). Bibliothèques dynamiques dans Contents/Frameworks, remplaçables.
  Sources : https://ffmpeg.org
libsrt 1.5.7 (Haivision) — Mozilla Public License 2.0 (libsrt-MPL-2.0.txt). Sources : https://github.com/Haivision/srt
OpenSSL (utilisé par libsrt) — Apache License 2.0 (OpenSSL-Apache-2.0.txt). Sources : https://www.openssl.org
MediaMTX $MEDIAMTX_VERSION — MIT (MediaMTX-MIT.txt). Sources : https://github.com/bluenviron/mediamtx

Pour obtenir les sources exactes de ces composants, ou remplacer une bibliothèque, voir aussi docs/decisions/0002
dans le dépôt de Lyne Presenter.
EOF

# --- Signature ad hoc (les binaires réadressés doivent être signés pour s'exécuter sur Apple Silicon) -------------
codesign --force --deep --sign - "$APP" >/dev/null 2>&1 || { echo "Signature ad hoc impossible." >&2; exit 1; }

# --- Vérification : aucun binaire du paquet ne dépend de l'extérieur -----------------------------------------------
REPORT="$DIST/verification.txt"
: >"$REPORT"
outside=0
find "$APP" -type f \( -perm -u+x -o -name "*.dylib" \) | while IFS= read -r file; do
    file "$file" | grep -q "Mach-O" || continue
    otool -L "$file" | tail -n +2 | awk '{ print $1 }' | grep -E "^/opt/homebrew|^/usr/local|Library/Caches|^$HOME" \
        | sed "s|^|$file -> |" >>"$REPORT" || true
done
if [ -s "$REPORT" ]; then
    echo "Des binaires dépendent encore de l'extérieur :" >&2
    head -20 "$REPORT" >&2
    exit 1
fi
min_os=$(find "$APP" -type f \( -perm -u+x -o -name "*.dylib" \) -print0 | xargs -0 file | grep Mach-O | cut -d: -f1 \
    | while IFS= read -r file; do otool -l "$file" | grep -A4 LC_BUILD_VERSION | awk '/minos/ { print $2 }' | head -1; done \
    | sort -t. -k1,1n -k2,2n | tail -1)
echo "Aucune dépendance hors du paquet. macOS minimum exigé par les binaires : $min_os" | tee "$REPORT"

# --- Image disque ----------------------------------------------------------------------------------------------------
STAGE="$DIST/dmg"
mkdir -p "$STAGE"
ditto "$APP" "$STAGE/Lyne Studio.app"
ln -s /Applications "$STAGE/Applications"
cp "$LIC/LISEZ-MOI.txt" "$STAGE/Composants tiers.txt"
hdiutil create -quiet -volname "Lyne Studio $VERSION" -srcfolder "$STAGE" -ov -format UDZO "$DMG"
rm -rf "$STAGE"
echo "Prêt : $DMG ($(du -h "$DMG" | cut -f1)) ; application $(du -sh "$APP" | cut -f1)."
