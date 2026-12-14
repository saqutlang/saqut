# Açık sorular (frontend0 raporundan devreden)

`docs/reports/frontend0.md` §5'teki sorulardan frontend1 turunda cevaplananlar (geç başlatılan yerel → `uninit`+`init`;
uzunluklu dizi → `array_new_zero`; RC optimizasyonunun yeri → HeavyIR `rc-opt`) burada yok. Aşağıdakilere bu turda
**kod olarak dokunulmadı**. Frontend1 turunda ortaya çıkan yeni sorular `docs/reports/frontend1.md` §4'te.

1. **HeavyIR için ortak bir `Builder` açılsın mı?**
   Bugün HeavyIR komutlarını yalnızca `Parser.cpp` ve frontend0'ın küçük `Gen::emit` yardımcısı kuruyor (LightIR'ın
   `Builder.h`'si var, HeavyIR'ınki yok). Kalıcı frontend aynı yardımcıyı yeniden yazmak zorunda kalır ve tip denetimini
   yalnızca verifier'a bırakır.
   *Önerim:* Evet; `src/heavyir/Builder.h` (komut başına tipli yardımcı, konum bağlama, `$değişken`/`%geçici` ayrımı) kalıcı
   frontend'den önce yapılsın. `PARKING.md`'ye eklendi.

2. **Kalıcı dilde struct alanları referans içerebilsin mi?**
   frontend0'da struct alanı referans (string/class/dizi) olamaz; bu, bir dönem HeavyIR'ın referans alanlı struct `$değişkenini`
   başlatamamasından kalma bir dil kısıtıydı. `uninit`+`init` ile HeavyIR artık referans alanlı struct yerelini
   taşıyabiliyor (`tests/hir/uninit_struct.hir`), ama frontend0 kısıtı kaldırmadı: struct kopyası/ataması/geçirilmesi her yerde
   retain/release gerektirir (kopyada `retain Struct`, atamada eski değerin `release`'i).
   *Önerim:* Önce dil tasarımı kararı verilsin (değer mi, referans mı anlamı). Değer anlamı isteniyorsa kısıt kalkabilir ama RC
   kuralları listesi (docs/heavyir-ownership.md §b) struct için genişler.

3. **`docs/heavyir-ownership.md` ayrı belge olarak yazılsın mı?**
   Bu soru frontend0 raporunda "şu an `heavyir-lowering.md` içinde dağınık" diye soruldu. frontend1 Adım 1'de yazıldı ve
   komut-değişmezlik testi eklendi; `heavyir-lowering.md` oradan bağlantı veriyor. Artık açık değil, yalnızca onay bekliyor.
   *Önerim:* Belge tek doğruluk kaynağı kalsın; komut eklemek artık tabloya satır eklemeyi zorunlu kılıyor (test).

4. **AOT için ASan: `libsaqutrt.a` ASan'lı derlenip AOT nesnesine `asan` verilsin mi?**
   Şu an "ASan temiz" yalnızca ASan'lı `saqut` içinde JIT koşusu demek; AOT'de çalışan çıktı (ve `libsaqutrt.a`) enstrümante değil.
   Use-after-free'yi AOT yolunda ASan olmadan yalnızca "yeniden kullanılan bellek" hilesi yakalıyor.
   *Önerim:* Evet, ama ikinci bir derleme hedefi (`build-asan` için `libsaqutrt-asan.a`) ve AOT için `-fsanitize=address`
   bağlama gerekir; kalıcı frontend sonrasına bırakılabilir. `PARKING.md`'ye eklendi.

5. **`FE0_MUTATE` türü RC mutasyon taraması kalıcı frontend'in CI'ına taşınsın mı?**
   12 frontend0 mutasyonu ve 5 rc-opt mutasyonu `scripts/fe0_mutation.sh` ile koşuyor ve hepsi yakalanıyor; sızıntı sayacı
   use-after-free'yi yakalamadığı için bu tarama (ve "junk" ile belleği yeniden kullanan testler) gerçek güvenceyi sağlıyor.
   Maliyeti: tam tarama ≈ 70 sn + 5 hızlı koşu, mutasyon anahtarları üretim kodunda `getenv` okuyor.
   *Önerim:* Evet, ama anahtarları derleme zamanı bayrağıyla (`-DSAQUT_MUTATION_TESTS`) üretim ikilisinden çıkar.

6. **Parametreler değişmez kalsın mı, yoksa atanan parametre için yerel kopya mı üretelim?**
   frontend0'da parametre ataması derleme hatası (`tests/sqt-neg/param_assign.sqt`); HIR'da `%param` zaten değişmez.
   Dil C tarzı katı olduğundan alışkın olunan "parametreyi kullanıp değiştirmek" yazılamıyor ve her seferinde yerel kopya gerekiyor.
   *Önerim:* Değişmez kalsın (sahiplik modelini sade tutuyor: parametre ödünç, kopya sahipli yerel); gerekirse derleyici
   hata mesajına "yerel kopya yapın" ipucu eklesin.
