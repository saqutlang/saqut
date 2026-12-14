# Ajan promptu: v2'yi GitHub'a bağla ve push et

GENEL KURALLAR
- Adımları sırayla yap; her adımda durma, soruları sonda RAPOR'da topla.
- Test atlama, stub yazma, mevcut testi gevşetme yok.
- Küçük kararda katı (geri alınabilir, daha az şey değiştiren) olanı seç ve raporla. Büyük kararı (varsayılan dalı
  değiştirmek, mevcut dal/etiket silmek, geçmişi yeniden yazmak, lisans/README değişikliği) **yapma**, soru yaz.
- **Yasak:** `--force`/`--force-with-lease` push, mevcut herhangi bir dal veya etikete push, dal/etiket silme,
  GitHub'da varsayılan dalı değiştirme, LICENSE ve README dosyalarına dokunma.
- Her alt adımın sonunda rapora `SON DURUM: ...` satırı yaz.
- Uzak repo: `https://github.com/saqutlang/saqut` (public). v1 dalları (`1.0.1` varsayılan, `0.x`, `issue-*` vb.)
  ve etiketleri (`v1.0.1` …) olduğu gibi kalacak. v2 kendi geçmişiyle `v2` dalına gidecek.

## ADIM 1 — Ön koşullar

SORUN: Push öncesi yetki ve yerel durum bilinmiyor.
ÇÖZÜM:
- `gh auth status` ve `gh api repos/saqutlang/saqut --jq .permissions` ile push yetkisini doğrula.
- `git ls-remote https://github.com/saqutlang/saqut` çıktısında `refs/heads/v2` ve `refs/tags/v2.0.0-alpha`
  **olmadığını** doğrula. Varsa dur, üzerine yazma, soru yaz.
- Yerel v2 kaynak klasörü git deposu mu? Değilse `git init -b v2`. Depoysa mevcut geçmişi koru (squash yok);
  aktif dalı `v2` yap (yeniden adlandırma yerel, geri alınabilir).
Testler: yok (salt okuma).
KABUL: Yetki "push: true"; uzakta `v2` dalı ve `v2.0.0-alpha` etiketi yok; yerel dal `v2`.

## ADIM 2 — Repoya girmemesi gerekenler

SORUN: Derleme çıktısı, büyük ikili dosya veya gizli bilgi public repoya gidebilir.
ÇÖZÜM:
- `.gitignore`'u kontrol et; yoksa yaz: `build*/`, derleme ara dosyaları, AOT çıktıları, `*.o`, `*.a`, `*.so`,
  çekirdek dökümleri, editör dosyaları. `bench/` ve `tests/` kaynakları **girer**.
- `git status --ignored` ve `git ls-files` ile izlenen dosyaları listele. 1 MB üstü her dosyayı rapora yaz.
- Gizli bilgi taraması: `git grep -nIiE 'api[_-]?key|secret|token|password|BEGIN .*PRIVATE KEY'` ve geçmişte varsa
  `git log -p | grep` ile aynısı. Bulursan **push etme**, soru yaz.
- `.env`, kişisel yol/kullanıcı adı içeren yapılandırma dosyalarını izleme dışı bırak.
Testler: `git ls-files | xargs du -k | sort -n | tail` çıktısı rapora.
KABUL: İzlenen dosyalarda derleme çıktısı yok, gizli bilgi bulgusu yok (ya da push durdurulmuş ve soru yazılmış).

## ADIM 3 — Push edilecek durum yeşil mi

SORUN: Public repoya kırık bir durum gitmesin.
ÇÖZÜM: Temiz bir klasöre `git clone` (yerel depodan) yapıp oradan sıfırdan derle; normal ve ASan derlemesinde
`saqut test` ve `scripts/fe0_mutation.sh` koş. Böylece repoda eksik dosya varsa (izlenmeyen ama derlemede gereken) yakalanır.
Testler: normal `saqut test`, ASan `saqut test`, `scripts/fe0_mutation.sh` (frontend0 12 + rc-opt 5 mutasyon).
KABUL: Temiz klondan derleme başarılı; iki pakette "tüm testler geçti"; 17/17 mutasyon yakalandı. Sayılar
frontend1 raporundakiyle (LightIR 15, HeavyIR 331, sqt 140, debug 93) karşılaştırılıp rapora yazılır; fark varsa açıkla.
Herhangi biri kırmızıysa push yok, rapora yaz.

## ADIM 4 — Commit, push, etiket

SORUN: v2 uzakta yok.
ÇÖZÜM:
- Bekleyen değişiklikleri tek commit'le kaydet (mesaj: `v2: ilk push (frontend1 sonrası durum)`).
- `git remote add origin https://github.com/saqutlang/saqut` (varsa URL'yi doğrula).
- `git push -u origin v2` (force yok).
- Açıklamalı etiket: `git tag -a v2.0.0-alpha -m "saQut v2 alfa: backend + frontend0 + frontend1"`, sonra
  `git push origin v2.0.0-alpha`.
Testler: `git ls-remote origin` çıktısında `refs/heads/v2` ve `refs/tags/v2.0.0-alpha` var, etiketin işaret ettiği commit
yerel `v2` HEAD ile aynı; v1 dallarının SHA'ları ADIM 1'deki çıktıyla birebir aynı.
KABUL: v2 dalı ve etiket uzakta; başka hiçbir uzak ref değişmedi (önce/sonra `ls-remote` farkı yalnızca bu iki satır).

## ADIM 5 — Uzaktan doğrulama

SORUN: Push edilenin gerçekten derlendiğini uzaktan görmek.
ÇÖZÜM: Yeni bir geçici klasöre `git clone -b v2 https://github.com/saqutlang/saqut` yap, normal derleme + `saqut test`.
Testler: normal `saqut test` (ASan ve mutasyon ADIM 3'te aynı içerikle koşuldu; içerik aynıysa tekrarlama, commit SHA'sını eşleştirerek kanıtla).
KABUL: GitHub'dan alınan klon derleniyor ve testler geçiyor; klon HEAD SHA'sı = push edilen SHA.

## RAPOR

`docs/reports/github-push.md` dosyasına (ve commit etme; bir sonraki turda girecek) şunları yaz:
1. Her adımın sonucu ve `SON DURUM` satırları.
2. `ls-remote` önce/sonra farkı.
3. İzlenen en büyük 10 dosya, `.gitignore`'a eklenenler, gizli bilgi taraması sonucu.
4. Test sayıları (normal / ASan / mutasyon) ve frontend1 raporuyla farkı.
5. Verdiğin küçük kararlar.
6. Sorular (yapmadığın büyük kararlar). Özellikle: varsayılan dal ne olmalı; LICENSE (MIT'e geçiş düşünülüyor, dokunma)
   ve README (sonra düzeltilecek, dokunma) için şu anki durum ne.
