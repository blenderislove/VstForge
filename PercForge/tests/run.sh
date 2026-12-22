#!/usr/bin/env bash
# PercForge engine tests: plain g++, no JUCE needed. Run from anywhere:  PercForge/tests/run.sh  (--full adds ASan)
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p bin
CXX="${CXX:-g++}"
"$CXX" -std=c++17 -O2 -Wall -Wextra -I../Source -I../../common perctest.cpp -o bin/perctest
./bin/perctest
"$CXX" -std=c++17 -O2 -Wall -Wextra -I../Source -I../../common jamtest.cpp -o bin/jamtest
./bin/jamtest
"$CXX" -std=c++17 -O2 -Wall -Wextra -pthread -I../Source -I../../common kit3dtest.cpp -o bin/kit3dtest
./bin/kit3dtest
"$CXX" -std=c++17 -O2 -Wall -Wextra -pthread -I../Source -I../../common drummertest.cpp -o bin/drummertest
./bin/drummertest
# kit parts must not touch or pass through each other (needs numpy + scipy; skipped without them)
if python3 -c "import numpy, scipy" 2>/dev/null; then python3 ../tools/check_kit_overlaps.py | tail -1; fi
if [[ "${1:-}" == "--full" ]]; then
    "$CXX" -std=c++17 -O1 -g -fsanitize=address,undefined -I../Source -I../../common perctest.cpp -o bin/perctest_asan
    ./bin/perctest_asan >/dev/null && echo "perctest (ASan) ok"
fi
