#!/usr/bin/env bash
# PedalForge engine tests: plain g++, no JUCE needed. Run from anywhere:
#   PedalForge/tests/run.sh          quick tests (~1 min)
#   PedalForge/tests/run.sh --full   + the dimmed-controls scan (~4 min), AddressSanitizer and ThreadSanitizer runs
#   PedalForge/tests/run.sh --reverb   reverb metrics, new engine vs reference/reverb_v1, + audio A/B renders
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p bin renders
CXX="${CXX:-g++}"
FLAGS="-std=c++17 -O2 -Wall -Wextra"
fail=0
build() { "$CXX" $FLAGS "$@"; }
run() { echo "== $1"; if ! "./bin/$1" "${@:2}"; then echo "!! $1 FAILED"; fail=1; fi; }

mode="${1:-quick}"
if [[ "$mode" == "--reverb" ]]; then
    build -DNEWPARAMS rvmetrics.cpp -o bin/rv_new
    build -DENGINE='"reference/reverb_v1/PedalEngine.h"' rvmetrics.cpp -o bin/rv_old
    build rvab.cpp -o bin/rvab_new
    build -DENGINE='"reference/reverb_v1/PedalEngine.h"' rvab.cpp -o bin/rvab_old
    names=(x Plate Room Chamber Hall Cathedral Shimmer Gated Reverse Bloom Cloud Swell Chorale)
    printf "ideal decaying noise:   "; ./bin/rv_new -1
    for t in 1 2 3 4 5 6 7 8 9; do
        printf "%-9s old " "${names[$t]}"; ./bin/rv_old $t 0.5
        printf "%-9s new " "";            ./bin/rv_new $t 0.5
    done
    for t in 10 11 12; do printf "%-9s new " "${names[$t]}"; ./bin/rv_new $t 0.5; done
    echo "(ringing: lower = less metallic. dense@: ms until the tail is noise-like. Same level = fair A/B.)"
    for t in 1 4 6; do ./bin/rvab_old $t 0.55 6 renders/old_$t.raw; ./bin/rvab_new $t 0.55 6 renders/new_$t.raw; done
    if command -v ffmpeg >/dev/null; then
        for f in renders/*.raw; do ffmpeg -y -loglevel error -f f32le -ar 48000 -ac 2 -i "$f" "${f%.raw}.wav"; done
        echo "renders in $(pwd)/renders (old_N / new_N, N = 1 plate, 4 hall, 6 shimmer)"
    fi
    exit 0
fi

build -pthread boardtest.cpp -o bin/boardtest && run boardtest
build tunertest.cpp -o bin/tunertest && run tunertest
build htest.cpp    -o bin/htest     && run htest
build chordtest.cpp -o bin/chordtest && run chordtest
build -pthread -I../../common guitartest.cpp -o bin/guitartest && run guitartest
build chordnametest.cpp -o bin/chordnametest && run chordnametest
build rhythmtest.cpp -o bin/rhythmtest && run rhythmtest
build routing.cpp  -o bin/routing   && run routing
build looptest.cpp -o bin/looptest  && run looptest
build chain.cpp    -o bin/chain     && run chain
build pantest.cpp  -o bin/pantest   && run pantest
build snaptest.cpp -o bin/snaptest  && run snaptest
build basstest.cpp -o bin/basstest && run basstest
build facetest.cpp -o bin/facetest  && run facetest
build synthfxtest.cpp -o bin/synthfxtest && run synthfxtest
build unity.cpp    -o bin/unity     && (cd renders && ../bin/unity >/dev/null && echo "== unity (levels per effect) ok") || fail=1

if [[ "$mode" == "--full" ]]; then
    build verify.cpp -o bin/verify && run verify
    "$CXX" -std=c++17 -O1 -g -fsanitize=address,undefined routing.cpp -o bin/routing_asan && run routing_asan
    "$CXX" -std=c++17 -O1 -g -fsanitize=address,undefined looptest.cpp -o bin/looptest_asan && run looptest_asan
    "$CXX" -std=c++17 -O1 -g -fsanitize=address,undefined -pthread boardtest.cpp -o bin/boardtest_asan && run boardtest_asan
    "$CXX" -std=c++17 -O1 -g -fsanitize=thread -pthread boardtest.cpp -o bin/boardtest_tsan && run boardtest_tsan
fi
[[ $fail == 0 ]] && echo "ALL OK" || { echo "SOME TESTS FAILED"; exit 1; }
