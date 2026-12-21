# Devir notu (2026-12-22)

Yeni gelen (insan ya da ajan) buradan başlar. Kararların tek kaynağı `DECISIONS.md`, plan ve açık sorular `PLAN.md`, kurallar `CLAUDE.md`. Bu dosya yalnız nerede kalındığını anlatır; çelişirse onlar geçerlidir.

## Çalışma biçimi
- Mimar kararları ve görev dosyalarını yazar, uygulamayı alt ajan yapar (Sonnet 5.6, low effort), mimar raporu koda ve testlere karşı kendisi doğrular.
- Kullanıcıya sorulacaklar: dilin yazımı ve davranışı (özellikle thread'ler), CLI. Mimarın kararı: arka uç, bellek, optimizasyon, FFI yazımı.
- Sohbette karar kodu (K-120 gibi) kullanılmaz, içerik düz cümleyle anlatılır. Kullanıcının soru sorduğu şey hemen karar diye yazılmaz.
- Push serbest (GitHub şimdilik yedek): dal `v2`, düz push. Repo public: kişisel bilgi yok.

## Neredeyiz
- **Bitti:** referans sayımı + döngü toplayıcı, bellek ayırıcı, green thread altyapısı (zamanlayıcı, kesme, sysmon).
- **Thread'ler, tek OS thread (S-1):** `channel<T>`, `spawn`, sahiplik kuralları, taşıma/`copy` bitti ve doğrulandı (sqttest 1351 kontrol / 348 program / 0 hata, normal ve ASan; Release ve ASan `saqut test` 0 hata).
- **Şu an çalışan (S-1b):** `NEXT-MISSION-THREADS.md` sonundaki bölüm: `onMessage`, `share`/`shared<T>`, `mutex`, `atomic`, `lock`, ölü yerelin taşımayı engellememesi, thread'de yığın taşmasının yalnız o thread'i bitirmesi, fonksiyon sonucunun sahipli sayılması, Debug derlemesindeki 114 dwarfdump hatası. Rapor `REPORT-T.md` "FAZ S-1b"ye yazılır. Çalışma ağacındaki commit edilmemiş `src/`, `std/`, `tests/` değişiklikleri bu işindir.

## Sıradaki işler
1. S-1b'yi doğrula: testleri kendin koş, bozma denemeleri yaz, seçili bench'leri yinele, push et.
2. **ADR-8, thread'leri çekirdeklere dağıtma (Go gibi), henüz yazılmadı.** Bilinen zorluklar:
   - Döngü toplayıcı bugün isolate'in bütün yığınını geziyor (K-113). Thread'ler OS thread değiştirince başka thread'in nesnelerine dokunur, yarış olur. Aday: thread başına aday listesi. Tamponsuz tasarım hız için seçilmişti; `binary_trees` ve `tree_parse` gerilemesi ölçülmeli.
   - Ayırıcı: başka OS thread'inin sayfasındaki nesnenin bırakılması (uzak bırakma listesi).
   - Taşınan düğümler gönderenin aday listesinde kalmamalı.
   - Ana thread diğerlerinden etkilenmemeli (K-120/7, K-121/9). `shared<T>` sayacı atomik; diğer sayaçlar atomik olmadan kalmalı.
   - Önce prototip ve ölçüm. Thread kullanmayan programlar belirgin yavaşlarsa kullanıcıya seçenekle git.
3. S-2: çok çekirdek uygulaması, veri yarışı denetimi (TSan), çekirdek sayısına göre hızlanma bench'i.
4. FFI (yön: K-122): bildirimler gömülü `.sqt`, C sembolü doğrudan çağrılır, host kodu tek klasörde. Birlikte bağımsız kurulum: LLVM'i statik bağlama, LLD'yi gömme.
5. LSP, DAP, CLI.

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
