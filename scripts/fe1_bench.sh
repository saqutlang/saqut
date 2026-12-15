#!/bin/bash
# sort5000 run time (bench/sort5000.hir, JIT -O3, the "run" time, the mean of 5 measurements).
#   usage: scripts/fe1_bench.sh [saqut-path] [number of measurements]
export LC_ALL=C
SQ=${1:-build/saqut}
N=${2:-5}
mean() { # $@ = saqut arguments
  local sum=0 i t
  for i in $(seq $N); do
    t=$($SQ "$@" --time 2>&1 >/dev/null | sed -n 's/.*run: \([0-9.]*\) ms.*/\1/p')
    sum=$(echo "$sum + $t" | bc -l)
  done
  printf "%.1f" $(echo "$sum / $N" | bc -l)
}
echo "rc-opt on : $(mean run bench/sort5000.hir) ms"
echo "rc-opt off: $(mean run bench/sort5000.hir --no-rc-opt) ms"
