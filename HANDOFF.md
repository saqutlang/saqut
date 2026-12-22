# Devir notu (2026-12-22)

Yeni gelen (insan ya da ajan) buradan başlar. Kararların tek kaynağı `DECISIONS.md`, plan ve açık sorular `PLAN.md`, kurallar `CLAUDE.md`. Bu dosya yalnız nerede kalındığını anlatır; çelişirse onlar geçerlidir.

## Çalışma biçimi
- Mimar kararları ve görev dosyalarını yazar, uygulamayı alt ajan yapar (Sonnet 5.6, low effort), mimar raporu koda ve testlere karşı kendisi doğrular.
- Kullanıcıya sorulacaklar: dilin yazımı ve davranışı (özellikle thread'ler), CLI. Mimarın kararı: arka uç, bellek, optimizasyon, FFI yazımı.
- Sohbette karar kodu (K-120 gibi) kullanılmaz, içerik düz cümleyle anlatılır. Kullanıcının soru sorduğu şey hemen karar diye yazılmaz.
- Push serbest (GitHub şimdilik yedek): dal `v2`, düz push. Repo public: kişisel bilgi yok.

## Neredeyiz
- **Bitti:** referans sayımı + döngü toplayıcı, bellek ayırıcı, green thread altyapısı (zamanlayıcı, kesme, sysmon).
- **Thread'ler, tek OS thread (S-1, S-1b):** dilin thread özelliklerinin hepsi (`spawn`, `channel`, `onMessage`, `share`, `mutex`, `atomic`, `lock`) bitti ve mimarca doğrulandı: sqttest 1502 kontrol / 393 program / 0 hata (Debug, Release, ASan), `saqut test` üçünde de 0 hata.
- **Şu an çalışan (S-2):** `NEXT-MISSION-S2.md`, thread'leri çekirdeklere dağıtma; tasarım `docs/ADR.md` ADR-9. Rapor `REPORT-T.md` "FAZ S-2"ye. Çalışma ağacındaki commit edilmemiş `src/`, `std/`, `tests/` değişiklikleri bu işindir.
- **ŞU AN (2026-12-22):** S-2e bitti, mimar doğruladı ve gönderildi: thread panic satırı, TSan (446 program, yük testleri, kırma programları temiz). Doğrulamada iki hata daha bulundu ve düzeltildi: `print(int)` içinde yığın taşması stdout kilidini kapalı bırakıp programı donduruyordu; kurucusuz generic sınıfın alan varsayılanı derleyiciyi çökertiyordu. README ve MIT lisansı `v2`'de. **Sıra:** S-2f denemesi, sürüm kipinde taşma, temizlik (`PLAN.md` temizlik planı), FFI, sonra LSP ve DAP. `list_churn`/`tree_build` ve 8 işçide `mutex` yavaşlaması kullanıcı isteğiyle ertelendi. Koşulmayanlar: tam mutasyon taraması, fuzz/fark testleri. İş takibi issue'larda değil `PLAN.md`'de; issue'lar bilgi yazısıdır (dizin #350).
- **Thread panic'i:** cevaplandı (K-128), tek satır stderr'e yazılır; uygulaması S-2d'den sonra (`NEXT-MISSION-S2.md` S-2e/0).

## Sıradaki işler
1. S-2 raporunu doğrula: testler (Debug, Release, ASan, TSan), bozma denemeleri, thread'siz bench'ler (gerileme ≤ %3), ölçekleme bench'leri; sonra push.
2. FFI (yön: K-122): bildirimler gömülü `.sqt`, C sembolü doğrudan çağrılır, host kodu tek klasörde. Birlikte bağımsız kurulum: LLVM'i statik bağlama, LLD'yi gömme.
3. LSP, DAP, CLI.

## Kullanıcının istekleri (karar kaydı değil, sırası gelince ele alınacak)
- **Bağımsız kurulum:** indir, vsix'i yükle, kodla. Python, devel paketi ya da derleyici kurdurma yok. Tek dosya olması şart değil. Bugünkü durum: LLVM paylaşımlı bağlı, `saqut build` sistemdeki `c++`'ı çağırıyor, ikili glibc 2.38+ istiyor.
- **Kapsam:** Linux 5/6 ve üstü, io_uring öncelikli. Eski Linux ve macOS yok. Çekirdek ile glibc sürümü ayrıdır: Ubuntu 22.04 (2.35) ve Debian 12 (2.36) kapsamda ama bugünkü ikiliyle açılmaz.
- **DAP:** LLDB gömülmez, kendimiz yazarız. İlk hedef yalnız programı yavaşlatmayan breakpoint, adım adım ilerleme ve durunca bellek boyutu. Önerilen teknik: breakpoint konan satırın ilk baytını değiştirmek (`int3`), satır ve değişken yerini LLVM'in DWARF okuyucusundan almak. Koşullu breakpoint sonra; hot reload yok. Profil ayrı: optimize kodda örnekleme.
- **Cam kutu ve ipuçları:** derleyicinin yaptığı optimizasyonları göstermek; info / warning / otomatik düzeltme / error düzeyleri. Genel geçer kurallar yeterli, kanıt şartı yok. LSP ve DAP ile birlikte.
- Paket yöneticisi plandan çıktı.

## Bilinmesi gerekenler
- `pseudo/threads/16-send-field.sqt`'deki commit edilmemiş değişiklik kullanıcınındır; dokunma.
- `git stash` içinde "AK-1.2 aktör frontend yarım" var; aktör modeli bırakıldı, kullanma.
- `NEXT-MISSION-ACTOR.md` ve `NEXT-MISSION-AK12.md` geçersizdir (aktör modeli).
- "Eskiden de vardı" iddiasını aynı derleme tipiyle karşılaştırarak doğrula; Debug ile Release bir kez karıştı.
- Bench'ler tek başına koşulur: `taskset -c 2`, 5 koşu medyan, Release ikili.
