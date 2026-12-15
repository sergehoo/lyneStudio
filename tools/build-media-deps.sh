#!/bin/sh
# Construit pour Lyne Studio les bibliothèques de réception réseau, hors du dépôt (build/deps) :
#   - libsrt (MPL 2.0), chiffrement par OpenSSL (Homebrew, Apache 2.0), avec son relais srt-live-transmit (essais
#     seulement : il simule le téléphone, jamais livré avec Lyne) ;
#   - FFmpeg en version LGPL (jamais --enable-gpl, ni x264/x265), réduit à ce que Lyne utilise : réception SRT,
#     démultiplexage MPEG-TS, décodage H.264/HEVC par le matériel du Mac (VideoToolbox).
# Résultat dans ~/Library/Caches/LyneStudio/media-deps (hors du dépôt). Voir docs/decisions/0002-licence-qt-lgpl.md. Les archives sont celles des sites officiels, vérifiées par leur
# empreinte SHA-256 (relevée au premier téléchargement, le 15 décembre 2026) ; une empreinte différente arrête tout.
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DOWNLOADS="$ROOT/build/deps/downloads"
# La configuration de FFmpeg ne supporte pas d'espace dans ses chemins (le dossier du dépôt en a un) : sources et
# résultat vont dans le cache de l'utilisateur, sans espace. CMake les y cherche aussi (LYNE_MEDIA_DEPS pour changer).
DEPS="${LYNE_MEDIA_DEPS:-$HOME/Library/Caches/LyneStudio/media-deps}"
SOURCES="$DEPS/src"
PREFIX="$DEPS/prefix"
case "$DEPS" in *" "*) echo "Le dossier des dépendances ne doit pas contenir d'espace : $DEPS" >&2; exit 1 ;; esac
mkdir -p "$DEPS"
JOBS=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)

FFMPEG_VERSION=8.1.1
FFMPEG_SHA256=b6863adde98898f42602017462871b5f6333e65aec803fdd7a6308639c52edf3
SRT_VERSION=1.5.7
SRT_SHA256=017cd1e437ef2073a4dd10ddf7b55e86bc3d6ebac0393d13bd22f6a57055d32b

OPENSSL_ROOT=$(brew --prefix openssl@3 2>/dev/null || true)
if [ -z "$OPENSSL_ROOT" ] || [ ! -d "$OPENSSL_ROOT" ]; then
    echo "OpenSSL 3 (Homebrew) est nécessaire au chiffrement SRT : brew install openssl@3" >&2
    exit 1
fi

fetch() {
    url=$1; file=$2; sum=$3
    mkdir -p "$DOWNLOADS"
    if [ ! -f "$DOWNLOADS/$file" ]; then
        echo "Téléchargement de $file…"
        curl -fsSL --max-time 600 -o "$DOWNLOADS/$file.part" "$url"
        mv "$DOWNLOADS/$file.part" "$DOWNLOADS/$file"
    fi
    actual=$(shasum -a 256 "$DOWNLOADS/$file" | cut -d' ' -f1)
    if [ "$actual" != "$sum" ]; then
        echo "Empreinte inattendue pour $file : $actual (attendue $sum). Rien n'est construit." >&2
        exit 1
    fi
}

# Chaque archive dans son propre dossier neuf.
extract() {
    file=$1; dir=$2
    rm -rf "$SOURCES/$dir"
    mkdir -p "$SOURCES/$dir"
    tar -xf "$DOWNLOADS/$file" -C "$SOURCES/$dir" --strip-components 1
}

fetch "https://github.com/Haivision/srt/archive/refs/tags/v$SRT_VERSION.tar.gz" "srt-$SRT_VERSION.tar.gz" "$SRT_SHA256"
fetch "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz" "ffmpeg-$FFMPEG_VERSION.tar.xz" "$FFMPEG_SHA256"

# --- libsrt ---------------------------------------------------------------------------------------------
extract "srt-$SRT_VERSION.tar.gz" srt
cmake -S "$SOURCES/srt" -B "$SOURCES/srt/build" -G "Unix Makefiles" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_NAME_DIR="$PREFIX/lib" \
    -DENABLE_APPS=ON -DENABLE_SHARED=ON -DENABLE_STATIC=OFF -DENABLE_ENCRYPTION=ON -DUSE_ENCLIB=openssl-evp \
    -DOPENSSL_ROOT_DIR="$OPENSSL_ROOT" > "$DEPS/srt-configure.log"
cmake --build "$SOURCES/srt/build" -j "$JOBS" > "$DEPS/srt-build.log"
cmake --install "$SOURCES/srt/build" > "$DEPS/srt-install.log"

# --- FFmpeg (LGPL) --------------------------------------------------------------------------------------
extract "ffmpeg-$FFMPEG_VERSION.tar.xz" ffmpeg
cd "$SOURCES/ffmpeg"
PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig:$OPENSSL_ROOT/lib/pkgconfig" ./configure \
    --prefix="$PREFIX" --install-name-dir="$PREFIX/lib" \
    --enable-shared --disable-static --disable-programs --disable-doc --disable-debug \
    --disable-autodetect --enable-pthreads --enable-network --enable-videotoolbox --enable-libsrt \
    --disable-everything \
    --enable-protocol=libsrt,udp,file \
    --enable-demuxer=mpegts \
    --enable-decoder=h264,hevc,aac \
    --enable-parser=h264,hevc,aac \
    --enable-hwaccel=h264_videotoolbox,hevc_videotoolbox \
    --disable-avdevice --disable-avfilter --disable-swresample --disable-swscale \
    > "$DEPS/ffmpeg-configure.log"
# La licence annoncée doit être la LGPL : sinon, rien n'est installé.
if ! grep -q "^License: LGPL" "$DEPS/ffmpeg-configure.log"; then
    echo "FFmpeg n'annonce pas la licence LGPL (voir $DEPS/ffmpeg-configure.log) : rien n'est installé." >&2
    exit 1
fi
make -j "$JOBS" > "$DEPS/ffmpeg-build.log"
make install > "$DEPS/ffmpeg-install.log"

echo "Prêt : $PREFIX (libsrt $SRT_VERSION, FFmpeg $FFMPEG_VERSION LGPL)."
grep "^License:" "$DEPS/ffmpeg-configure.log"
