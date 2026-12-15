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
# 22 `+ -` ile `* / %` aynı öncelik           23 `&` eşitlikten gevşek
# 24 `??` sol birleşimli                         25 karşılaştırma zinciri tanısız
# 26 tekli işleç `as`'tan gevşek                 27 `> >` (boşluklu) kaydırma sayılır
# 28 `bool() { }` lambda tanınmaz                 30 `?` üçlü sezgisi kapalı
# 31 catch/else zincirlenmez                      32 `move` her yerde serbest
# 33 `a = b = c` tanısız                          34 ifade yerinde else'siz if tanısız
# 35 `?` sezgisi satır sonunu yok sayar           36 `as<kip>` her ad kabul
# 40 same-offset diagnostic dedup off            41 depth limit effectively off (step 5)
# 47 recovery does not stop at a new line (swallows following statements)
# 48 unsupported construct accepted without diagnostic   49 array literal without diagnostic
# 50 for-each not recognized                              51 `weak` ignored silently
# 52 printer drops the space between unary minuses (`- -x` -> `--x`)   53 printer drops `as<mode>`
# 54 diagnostics dump omits the hint line
# 55 empty placeholder nodes are not clamped into the parent span   56 spanFrom may invert (begin > end)
# 43 export flag never set                        44 `Type name (` function pattern never recognized
# 45 missing `;` is silent                        46 class member group loses its access level
# Çıkış kodu: kontrol temiz değilse veya 1..son numaradan biri yakalanmadıysa 1.
FT=${1:-build-mutation/frontendtest}
MUTATIONS="$(seq 0 21) $(seq 22 28) $(seq 30 36) 40 41 43 44 45 46 47 48 49 50 51 52 53 54 55 56"
status=0
for n in $MUTATIONS; do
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
