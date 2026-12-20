#!/usr/bin/env bash
# SynthForge engine tests: plain g++, no JUCE needed. Run from anywhere:
#   SynthForge/tests/run.sh            checks every model (+ every preset's level, once packs exist)
#   SynthForge/tests/run.sh --render   also writes a short demo of each sound to tests/renders (WAV if ffmpeg is installed)
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p bin renders
CXX="${CXX:-g++}"
FLAGS="-std=c++17 -O2 -Wall -Wextra"
fail=0
run() { echo "== $1"; if ! "./bin/$1" "${@:2}"; then echo "!! $1 FAILED"; fail=1; fi; }

$CXX $FLAGS enginetest.cpp -o bin/enginetest && run enginetest
$CXX $FLAGS progtest.cpp -o bin/progtest && run progtest
if [[ -f leveltest.cpp ]]; then
    $CXX $FLAGS leveltest.cpp -o bin/leveltest && run leveltest
fi
if [[ "${1:-}" == "--render" && -f render.cpp ]]; then
    $CXX $FLAGS render.cpp -o bin/render && ./bin/render renders
    if command -v ffmpeg >/dev/null; then
        for f in renders/*.raw; do ffmpeg -y -loglevel error -f f32le -ar 48000 -ac 2 -i "$f" "${f%.raw}.wav"; done
    fi
    echo "renders in $(pwd)/renders"
fi
exit $fail
