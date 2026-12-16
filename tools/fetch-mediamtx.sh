#!/bin/sh
# Télécharge MediaMTX (MIT, https://github.com/bluenviron/mediamtx), la passerelle vidéo de Lyne Broadcast : elle reçoit
# les téléphones en WHIP et les redonne à Lyne en SRT. Archive officielle vérifiée par le fichier d'empreintes de la même
# publication ; rangée hors du dépôt, avec les autres bibliothèques de réception (~/Library/Caches/LyneStudio/media-deps).
set -eu

VERSION=v1.22.1
case "$(uname -m)" in
    arm64) ARCH=arm64 ;;
    x86_64) ARCH=amd64 ;;
    *) echo "Processeur non géré : $(uname -m)" >&2; exit 1 ;;
esac
DEPS="${LYNE_MEDIA_DEPS:-$HOME/Library/Caches/LyneStudio/media-deps}"
DOWNLOADS="$DEPS/mediamtx-downloads"
TARGET="$DEPS/mediamtx"
ARCHIVE="mediamtx_${VERSION}_darwin_${ARCH}.tar.gz"
BASE="https://github.com/bluenviron/mediamtx/releases/download/$VERSION"

mkdir -p "$DOWNLOADS"
curl -fsSL --max-time 300 -o "$DOWNLOADS/checksums.sha256" "$BASE/checksums.sha256"
if [ ! -f "$DOWNLOADS/$ARCHIVE" ]; then
    curl -fsSL --max-time 600 -o "$DOWNLOADS/$ARCHIVE.part" "$BASE/$ARCHIVE"
    mv "$DOWNLOADS/$ARCHIVE.part" "$DOWNLOADS/$ARCHIVE"
fi
expected=$(grep -E " \*?$ARCHIVE\$" "$DOWNLOADS/checksums.sha256" | cut -d" " -f1)
actual=$(shasum -a 256 "$DOWNLOADS/$ARCHIVE" | cut -d' ' -f1)
if [ -z "$expected" ] || [ "$expected" != "$actual" ]; then
    echo "Empreinte inattendue pour $ARCHIVE ($actual, attendue ${expected:-absente}) : rien n'est installé." >&2
    exit 1
fi
rm -rf "$TARGET"
mkdir -p "$TARGET"
tar -xzf "$DOWNLOADS/$ARCHIVE" -C "$TARGET"
chmod 755 "$TARGET/mediamtx"
echo "Prêt : $TARGET/mediamtx ($VERSION, empreinte vérifiée : $actual)"
