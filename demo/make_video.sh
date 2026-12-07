#!/bin/bash
# Renders the Deep Field demo video from a strings sample.
#
#   demo/make_video.sh <sample.mp3|wav> <workdir> [output.mp4]
#
# 1. decodes the sample to 48 kHz stereo float
# 2. demo_video: timeline -> soundtrack.wav (through the real engine) + frames.tsv + captions.tsv
# 3. the dev Linux build of the plugin (CXXFLAGS=-DDEEPFIELD_DEV, see README) renders every frame of the real UI
#    offscreen (DEEPFIELD_DEMO=<workdir>) into <workdir>/video.mp4 — needs a display (WSLg is fine)
# 4. muxes video + soundtrack, normalised to -14 LUFS with true peaks under -1 dBTP
set -euo pipefail

src=${1:?sample}; work=${2:?workdir}
mkdir -p "$work"; work=$(cd "$work" && pwd) # absolute: the render step runs from the plugin dir
out=${3:-$work/Deep Field demo.mp4}
here=$(cd "$(dirname "$0")/.." && pwd)

ffmpeg -loglevel error -y -i "$src" -ar 48000 -ac 2 -c:a pcm_f32le "$work/sample48k.wav"
g++ -std=c++17 -O2 -march=x86-64-v2 -ffast-math -fno-finite-math-only -o "$work/demo_video" "$here/demo/demo_video.cpp"
"$work/demo_video" "$work/sample48k.wav" "$work"

[ -x "$here/bin-linux/DeepField" ] || { echo "build the dev standalone first (README: Dev build)"; exit 1; }
(cd "$here" && DEEPFIELD_DEMO="$work" ./bin-linux/DeepField 2>&1 | grep "demo:")

I=$(ffmpeg -hide_banner -nostats -i "$work/soundtrack.wav" -af ebur128 -f null - 2>&1 | awk '/I:/ {v=$2} END {print v}')
gain=$(python3 -c "print(round(-14.0 - ($I), 2))")
tp=$(ffmpeg -hide_banner -nostats -i "$work/soundtrack.wav" -af "volume=${gain}dB,ebur128=peak=true" -f null - 2>&1 \
     | awk '/Peak:/ {v=$2} END {print v}')
gain=$(python3 -c "g=$gain; tp=$tp; print(round(g - max(0.0, tp + 1.0), 2))") # keep true peaks under -1 dBTP
echo "soundtrack: $I LUFS, applying ${gain} dB"

ffmpeg -loglevel error -y -i "$work/video.mp4" -i "$work/soundtrack.wav" -map 0:v -map 1:a -c:v copy \
       -af "volume=${gain}dB" -c:a aac -b:a 320k -ar 48000 -movflags +faststart -shortest "$out"
echo "wrote $out"
