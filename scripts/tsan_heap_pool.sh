#!/bin/bash
# Builds tests/tsan/heap_pool_tsan.cpp with ThreadSanitizer and runs it (K-117: the shared page pool).
set -e
cd "$(dirname "$0")/.."
out=${1:-/tmp/saqut-heap-pool-tsan}
c++ -std=c++20 -O1 -g -fsanitize=thread -Isrc tests/tsan/heap_pool_tsan.cpp src/runtime/heap.cpp \
    -o "$out"
"$out"
