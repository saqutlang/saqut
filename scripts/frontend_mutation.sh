#!/bin/bash
# Frontend mutasyon taraması: SAQUT_FRONTEND_MUTATE=N src/frontend/ koduna bilerek hata ekler.
# `frontendtest` (tests/frontend) her birini yakalamalı. İkili -DSAQUT_MUTATION_TESTS=ON ile derlenmiş
# olmalı (normal ikilide anahtar yoktur).   kullanım: scripts/frontend_mutation.sh [frontendtest-yolu]
#  0 kontrol (mutasyon yok, 0 başarısız beklenir)
#  1 tek başına CR satır sonu sayılmaz          2 CRLF iki satır sonu sayılır
#  3 sütun 0 tabanlı                             4 BOM atılmaz
#  5 lineColumn satır başı bayt önceki satıra   6 NUL baytı tanısız
#  7 UTF-8 ikinci bayt aralığı denetimsiz        8 tanı sınırı bir fazla
#  9 iç içe yorum derinliği sayılmaz             10 u64 taşma denetimi yok
# 11 baştaki sıfır (007) kabul                   12 `>` bitişik bayrağı hep false
# 13 newlineBefore hiç set edilmez               14 `{{`/`}}` kaçışı yok (hep hata)
# 15 bilinmeyen string kaçışı kabul              16 `///` belge bayrağı kapalı
# 17 `??` en uzun eşleşme değil iki `?`          18 `0x` hanesiz kabul
# 19 `.5` kabul                                  20 hata token'ı ilerlemez (koruma devreye girer)
# 21 string satır sonunda bitmez
# Çıkış kodu: kontrol temiz değilse veya 1..son numaradan biri yakalanmadıysa 1.
FT=${1:-build-mutation/frontendtest}
LAST=21
status=0
for n in $(seq 0 $LAST); do
  out=$(SAQUT_FRONTEND_MUTATE=$n timeout 120 "$FT" 2>&1)
  fails=$(echo "$out" | grep -c '\[FAIL\]')
  summary=$(echo "$out" | grep 'frontend testleri' | cut -c1-50)
  # özet satırı yoksa süreç öldü/takıldı: yakalanmış sayılır ama ayrıca belirtilir
  if [ -z "$summary" ]; then summary="ÇÖKTÜ (süreç öldü)"; [ "$fails" = 0 ] && fails=1; fi
  echo "FRONTEND-MUT $n: $fails başarısız | $summary"
  echo "$out" | grep '\[FAIL\]' | sed 's/^\[FAIL\] //' | sed 's#[^ ]*/tests/frontend/##' | cut -c1-110 | awk -F: '!seen[$1]++' | head -3 | sed 's/^/    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "HATA: kontrol (mutasyon yok) temiz değil"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "HATA: mutasyon $n YAKALANMADI"; status=1; fi
done
exit $status
