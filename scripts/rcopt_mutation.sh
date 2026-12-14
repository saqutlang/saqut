#!/bin/bash
# rc-opt mutasyon taraması: SAQUT_RCOPT_MUTATE=N geçişe (src/heavyir/RcOpt.cpp) bilerek hata ekler.
# tests/rcopt birim testleri ve tests/hir eşdeğerlik testleri (saqut hirtest) yakalamalı.
# İkili -DSAQUT_MUTATION_TESTS=ON ile derlenmiş olmalı (normal ikilide anahtar yoktur).
#   kullanım: scripts/rcopt_mutation.sh [saqut-yolu]   (varsayılan build-mutation/saqut)
#  0 kontrol (mutasyon yok, 0 başarısız beklenir) | 1 call olsa da sil | 2 field_set/array_set/array_push olsa da sil
#  3 başka release olsa da sil | 4 $değişkene yazılsa da sil | 5 release'in aynı değer olduğunu denetleme
# Çıkış kodu: kontrol temiz değilse veya 1..5'ten biri yakalanmadıysa 1.
SQ=${1:-build-mutation/saqut}
status=0
for n in 0 1 2 3 4 5; do
  out=$(SAQUT_RCOPT_MUTATE=$n "$SQ" hirtest 2>&1)
  fails=$(echo "$out" | grep -c 'FAIL')
  echo "RCOPT-MUT $n: $fails başarısız | $(echo "$out" | grep 'hir testleri' | cut -c1-50)"
  echo "$out" | grep -A1 'FAIL' | grep -v '^--' | paste - - | sed 's/\[FAIL\] //; s/  */ /g' | cut -c1-200 | sed 's/^/    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "HATA: kontrol (mutasyon yok) temiz değil"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "HATA: mutasyon $n YAKALANMADI"; status=1; fi
done
exit $status
