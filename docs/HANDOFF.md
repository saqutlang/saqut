# Devir notu (2026-12-23)

Yeni gelen (insan ya da ajan) buradan başlar. Kararların tek kaynağı `DECISIONS.md`, plan ve açık sorular `PLAN.md`, kurallar `CLAUDE.md`. Bu dosya yalnız nerede kalındığını anlatır; çelişirse onlar geçerlidir.

## Çalışma biçimi
- Mimar kararları ve görev dosyalarını yazar, uygulamayı alt ajan yapar (Sonnet 5.6, low effort), mimar raporu koda ve testlere karşı kendisi doğrular.
- Kullanıcıya sorulacaklar: dilin yazımı ve davranışı (özellikle thread'ler), CLI. Mimarın kararı: arka uç, bellek, optimizasyon, FFI yazımı.
- Sohbette karar kodu (K-120 gibi) kullanılmaz, içerik düz cümleyle anlatılır. Kullanıcının soru sorduğu şey hemen karar diye yazılmaz.
- Push serbest (GitHub şimdilik yedek): dal `v2`, düz push. Repo public: kişisel bilgi yok.

## Neredeyiz (2026-12-23)
- **alpha.1 için kod tamam:** çok çekirdekli thread'ler, `decimal`, FFI (dosya, sistem, süreç, sinyal), LSP ve DAP, komut satırı (`run`, `check`, `build`, `bench`, `ir`, `exec`, `docs`). TSan sürüm öncesi bir kez koşuldu, temiz. Yerelde ASan/TSan koşulmaz, GitHub'daki ASan işi yeter.
- **Sürüm paketi:** `scripts/package.sh` + `tests/package.sh`; dağıtılacak olan GitHub'da Ubuntu 22.04'te derlenir (`.github/workflows/package.yml`).
- **Hız:** karşılaştırmalı ölçüm (10 program, 6 dil) yapıldı; bulgular `PLAN.md` hızlandırma notlarında. İstenmeden optimizasyon yapılmaz.

## Sıradaki işler
1. **2.0.0-alpha.1 yayımlandı** (2026-12-23, ön sürüm, etiket `v2.0.0-alpha.1`). Yayın dosyaları `package` işinin sakladığı, denenmiş dosyalardır. Yeni sürüm: `CMakeLists.txt` sürüm metni, sitenin kurulum sayfası + `scripts/update-docs.sh`, push, iş yeşil, kullanıcı onayı, `gh release create`.
   `bench --profile` ayrı dalda (`profile`) yazılıyor.
2. Sonrası: hızlandırma notları, `decimal`'in kanal/kilit/atomik içinde kullanılması, ağ ve şifreleme FFI'leri. JSON ve XML ayrıştırıcılarını kullanıcı yazar.

## Kullanıcının istekleri (karar kaydı değil, sırası gelince ele alınacak)
- **Bağımsız kurulum:** indir, vsix'i yükle, kodla. Python, devel paketi ya da derleyici kurdurma yok. Tek dosya olması şart değil. Paket bunu karşılar: LLVM ve bağlayıcı içinde.
- **Kapsam:** Linux 5/6 ve üstü, io_uring öncelikli. Eski Linux ve macOS yok. En düşük glibc 2.35 (Ubuntu 22.04).
- **DAP:** LLDB gömülmez, kendimiz yazarız. İlk hedef yalnız programı yavaşlatmayan breakpoint, adım adım ilerleme ve durunca bellek boyutu. Önerilen teknik: breakpoint konan satırın ilk baytını değiştirmek (`int3`), satır ve değişken yerini LLVM'in DWARF okuyucusundan almak. Koşullu breakpoint sonra; hot reload yok. Profil ayrı: optimize kodda örnekleme.
- **Cam kutu ve ipuçları:** derleyicinin yaptığı optimizasyonları göstermek; info / warning / otomatik düzeltme / error düzeyleri. Genel geçer kurallar yeterli, kanıt şartı yok. LSP ve DAP ile birlikte.
- Paket yöneticisi plandan çıktı.

## Bilinmesi gerekenler
- `pseudo/threads/16-send-field.sqt`'deki commit edilmemiş değişiklik kullanıcınındır; dokunma.
- `git stash` içinde "AK-1.2 aktör frontend yarım" var; aktör modeli bırakıldı, kullanma.
- "Eskiden de vardı" iddiasını aynı derleme tipiyle karşılaştırarak doğrula; Debug ile Release bir kez karıştı.
- Bench'ler tek başına koşulur: `taskset -c 2`, 5 koşu medyan, Release ikili.
