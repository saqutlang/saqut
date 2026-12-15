#!/bin/bash
# Builder mutasyon taraması: SAQUT_BUILDER_MUTATE=N Builder'a (src/heavyir/Builder*.cpp/.h) bilerek hata ekler.
# `saqut-builder-tests` (tests/builder, src/driver/BuilderTests*.cpp) her birini yakalamalı. İkili -DSAQUT_MUTATION_TESTS=ON ile
# derlenmiş olmalı (normal ikilide anahtar yoktur).   kullanım: scripts/builder_mutation.sh [saqut-builder-tests-yolu]
#  0 kontrol (mutasyon yok, 0 başarısız beklenir)
#  1 compare operandlarını takas et            2 struct_new/obj_new alan sırasını yazma
#  3 placeBlock bloğu sona değil başa ekle      4 assignTo %geçici adını temizlemez
#  5 declareVariable tekrar denetimi yok        6 geçerli konumu komuta iliştirme
#  7 başlangıç komutları bloğa gider            8 fieldGet sonuç tipi hep ilk alanın tipi
#  9 declareBlock yerleştirilmiş blokları aramaz  10 callIndirect fonksiyon operandı sona kayar
# 11 functionReference tipi dönüş tipi          12 constSigned değeri int32'ye kırpar
# 13 binary() op denetimi yok                   14 replaceOperand yazmaz
# 15 iN/uN tip adı ayrılmış sayılmaz            16 beginFunction gövde-zaten-var denetimi yok
# 17 addField yinelenen alan adını kabul eder
# Çıkış kodu: kontrol temiz değilse veya 1..17'den biri yakalanmadıysa 1.
SQ=${1:-build-mutation/saqut-builder-tests}
status=0
for n in $(seq 0 17); do
  out=$(SAQUT_BUILDER_MUTATE=$n "$SQ" 2>&1)
  fails=$(echo "$out" | grep -c '\[FAIL\]')
  summary=$(echo "$out" | grep 'builder testleri' | cut -c1-50)
  # özet satırı yoksa süreç öldü: mutasyon yakalanmış sayılır ama çökme ayrıca belirtilir
  if [ -z "$summary" ]; then summary="ÇÖKTÜ (süreç öldü)"; [ "$fails" = 0 ] && fails=1; fi
  echo "BUILDER-MUT $n: $fails başarısız | $summary"
  echo "$out" | grep '\[FAIL\]' | sed 's/^ *\[FAIL\] builder: //' | cut -c1-110 | head -4 | sed 's/^/    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "HATA: kontrol (mutasyon yok) temiz değil"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "HATA: mutasyon $n YAKALANMADI"; status=1; fi
done
exit $status
