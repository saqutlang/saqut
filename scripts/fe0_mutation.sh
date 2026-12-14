#!/bin/bash
# frontend0 RC mutasyon taraması: FE0_MUTATE=N bir RC kuralını bilerek bozar (src/frontend0/Gen.cpp, "mut").
# Her mutasyon için tests/sqt JIT koşusu (SQT_FAST=1) hangi testlerde, hangi biçimde başarısız oldu?
#   kullanım: scripts/fe0_mutation.sh [saqut-yolu]
SQ=${1:-build/saqut}
for n in 0 1 2 3 4 5 6 7 8 9 10 11 12; do
  out=$(FE0_MUTATE=$n SQT_FAST=1 $SQ sqttest 2>&1)
  fails=$(echo "$out" | grep -c 'FAIL')
  sum=$(echo "$out" | grep 'sqt testleri')
  echo "MUT $n: $fails başarısız | $sum"
  echo "$out" | grep -A1 'FAIL' | grep -v '^--' | paste - - | sed 's/\[FAIL\] //; s/  */ /g' | cut -c1-230 | sed 's/^/    /'
done

# rc-opt mutasyonları (SAQUT_RCOPT_MUTATE=N, src/heavyir/RcOpt.cpp): rc-opt'a bilerek hata ekler.
# tests/rcopt birim testleri ve tests/hir eşdeğerlik testleri (saqut hirtest) yakalamalı.
#  1 call olsa da sil | 2 field_set/array_set/array_push olsa da sil | 3 başka release olsa da sil
#  4 $değişkene yazılsa da sil | 5 release'in aynı değer olduğunu denetleme
for n in 0 1 2 3 4 5; do
  out=$(SAQUT_RCOPT_MUTATE=$n $SQ hirtest 2>&1)
  fails=$(echo "$out" | grep -c 'FAIL')
  echo "RCOPT-MUT $n: $fails başarısız | $(echo "$out" | grep 'hir testleri' | cut -c1-50)"
  echo "$out" | grep -A1 'FAIL' | grep -v '^--' | paste - - | sed 's/\[FAIL\] //; s/  */ /g' | cut -c1-200 | sed 's/^/    /'
done
