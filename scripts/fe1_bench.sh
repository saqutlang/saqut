#!/bin/bash
# frontend1: sort5000 çalışma süresi (JIT -O3, "çalıştır" süresi, 5 ölçümün ortalaması).
#   kullanım: scripts/fe1_bench.sh [saqut-yolu] [ölçüm sayısı]
export LC_ALL=C
SQ=${1:-build/saqut}
N=${2:-5}
mean() { # $@ = saqut argümanları
  local sum=0 i t
  for i in $(seq $N); do
    t=$($SQ "$@" --time 2>&1 >/dev/null | sed -n 's/.*çalıştır: \([0-9.]*\) ms.*/\1/p')
    sum=$(echo "$sum + $t" | bc -l)
  done
  printf "%.1f" $(echo "$sum / $N" | bc -l)
}
echo "frontend0, rc-opt açık : $(mean run bench/sort5000.sqt) ms"
echo "frontend0, rc-opt kapalı: $(mean run bench/sort5000.sqt --no-rc-opt) ms"
echo "elle yazılmış HeavyIR   : $(mean run bench/sort5000.hir) ms"
