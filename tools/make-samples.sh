#!/bin/sh
# Génère les médias d'essai de samples/media avec ffmpeg.
# Contenus entièrement synthétiques (mire « testsrc2 » et sinusoïde de
# ffmpeg) : aucun texte biblique, aucune musique, aucun média protégé.
#
# Usage : tools/make-samples.sh
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="$ROOT/samples/media"
mkdir -p "$OUT"

command -v ffmpeg >/dev/null 2>&1 || { echo "ffmpeg introuvable : installez-le pour régénérer les échantillons." >&2; exit 1; }

FF="ffmpeg -hide_banner -loglevel error -y"
VIDEO="-f lavfi -i testsrc2=size=1280x720:rate=30"
SMALL="-f lavfi -i testsrc2=size=640x360:rate=30"
AUDIO="-f lavfi -i sine=frequency=440:sample_rate=48000"

# Vidéo standard : H.264 + AAC dans un MP4.
$FF $VIDEO $AUDIO -t 4 -c:v libx264 -preset veryfast -pix_fmt yuv420p -profile:v high \
    -c:a aac -b:a 128k -movflags +faststart "$OUT/lyne-mire-h264-aac.mp4"

# Charge : 1080p à 60 images/s, sans son, pour mesurer la cadence des sorties (autotest « charge mesurée »).
$FF -f lavfi -i testsrc2=size=1920x1080:rate=60 -t 5 -c:v libx264 -preset veryfast -crf 30 -pix_fmt yuv420p \
    -profile:v high -movflags +faststart "$OUT/lyne-mire-1080p60.mp4"

# HEVC (balise hvc1 attendue par les lecteurs Apple).
$FF $VIDEO $AUDIO -t 3 -c:v libx265 -preset veryfast -pix_fmt yuv420p -tag:v hvc1 -x265-params log-level=error \
    -c:a aac -b:a 128k -movflags +faststart "$OUT/lyne-mire-hevc-aac.mp4"

# ProRes 422 dans un MOV (courant en production vidéo).
$FF $SMALL $AUDIO -t 1 -c:v prores_ks -profile:v 2 -pix_fmt yuv422p10le -c:a pcm_s16le "$OUT/lyne-mire-prores.mov"

# VP9 + Opus dans un WebM : sert d'exemple de codec qui peut manquer.
$FF $SMALL $AUDIO -t 3 -c:v libvpx-vp9 -b:v 600k -deadline realtime -cpu-used 8 -c:a libopus "$OUT/lyne-mire-vp9-opus.webm"

# MPEG-2 dans un conteneur MPEG : autre exemple de format ancien.
$FF $SMALL $AUDIO -t 3 -c:v mpeg2video -b:v 1500k -c:a mp2 "$OUT/lyne-mire-mpeg2.mpg"

# Audio seul.
$FF $AUDIO -t 3 -c:a aac -b:a 128k "$OUT/lyne-la-440.m4a"
$FF $AUDIO -t 3 -c:a libmp3lame -b:a 128k "$OUT/lyne-la-440.mp3"

# Image fixe.
$FF $VIDEO -frames:v 1 "$OUT/lyne-mire.png"

# Fichier corrompu : octets pseudo-aléatoires déguisés en MP4 (reproductible).
awk 'BEGIN { srand(42); for (i = 0; i < 40000; i++) printf "%c", int(rand() * 255) + 1 }' > "$OUT/lyne-corrompu.mp4"

ls -lh "$OUT"
