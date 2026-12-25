# Etki analizi: önümüzde ne var? (2026-12-25)

Kullanıcı istedi: "geleceği görmesini istiyorum". Bu bir **analizdir, karar değildir**; hiçbir maddesi yapılacak iş
sayılmaz. "Denendi" yazan her şey bugün çalıştırıldı (i5-10200H, 8 çekirdek; makine yüklüydü, yük ~24, süreler kabadır).

## 1. Sorulmadan söylemem gereken beş şey

1. **`saqut build` yalnız derleyen bilgisayarın işlemcisine göre kod üretiyor (denendi).** Basit bir dizi döngüsünde
   AVX komutları (`vmovupd ymm`) çıktı; kod `detectHost()` kullanıyor (`src/backend/Jit.cpp`, `selectHost`). O program
   bu komutları tanımayan bir işlemcide `Illegal instruction` ile ölür. Clang, Rust ve Go varsayılanda ortak
   x86-64 üretir. **Öneri (2.0'dan önce):** `build` ortak düzeyi hedeflesin, `run` bugünkü gibi kalsın, isteyen
   `--cpu native` yazsın. Bedeli: `build` çıktısı bazı döngülerde `run`'dan yavaş olur, ölçülmeli.
2. **FFI, paketteki eski `libstdc++` yüzünden `saqut run`'da C++ kütüphanelerini açamaz (denendi).** Paketteki sürüm
   GLIBCXX 3.4.30, bu sistemdeki 3.4.36. Önce paketteki yüklenince `libQt6Core`, `libopencv_core`, `libprotobuf`
   "version not found" deyip açılmadı; `libz`, `libsqlite3` açıldı. zlib sınavı bunu **göstermez**.
   **Öneri:** `libstdc++`'ı derleyiciye gömmek ya da sistemdeki yeniyse onu seçmek; FFI'den önce karara bağlanmalı.
3. **C kodu 256 KiB'lik yığında koşacak.** HTTP sunucusunda her istek bir `spawn`, yani asıl kullanım tam da bu.
   Taşarsa program ölür. Go, C'yi işletim sisteminin büyük yığınına geçerek çağırır. **Öneri:** yığın değiştirmeyi
   baştan yapmak; sonradan eklemek C'den saQut'a geri çağrıların hepsini yeniden yazdırır.
4. **`Error` yalnız metin taşıyor** (tek alanı `message`). Program "dosya yok" ile "izin yok"u ayıramaz, metne bakmak
   zorunda kalır; kütüphaneler çoğalınca ileti metni değiştirmek kod kırar. **Öneri:** 2.0'dan önce `code` alanı
   konuşulsun; sonradan eklemek mümkün ama yazılmış kütüphaneler boş bırakır.
5. **Std her derlemede baştan iyileştiriliyor.** `config.sqt` 4,4–6,4 s, `wordfreq.sqt` 1,6–1,8 s sürdü; `check` ise
   0,2 s'nin altında. Sürenin %85–95'i LLVM. Std büyüdükçe her program yavaşlar.

## 2. Panic bugün ne yapıyor?

**Bütün thread'leri öldürmüyor** (bugün yeniden denendi): `spawn` edilen thread'de panic yalnız onu öldürür, `main`
sürer. `main`'deki panic programı bitirir (101). `extern` bunu değiştirir: C'nin **içindeki** çökme her zaman bütün
programı öldürür ve yakalanamaz. Tam tablo: `docs/FAILURES.md`.

## 3. `extern` başımıza ne açar?

| Dert | Neden | Şimdiden yapılacak |
|---|---|---|
| "saQut programı belleği bozmaz" sözü biter | yanlış imza sessizce yanlış sonuç verir; hata başka yerde patlar | `check`/`build` hangi dosyanın hangi kütüphaneye bağlandığını listelesin |
| "Tek dosya, her yerde çalışır" biter | hedef bilgisayarda da `.so` gerekir | `build` gereken kütüphaneleri yazsın |
| `run` çalışır, `build` çalışmaz (ya da tersi) | iki yolun arama yeri ve `libstdc++`'ı farklı | her FFI testi iki yolla koşsun |
| İmzaları herkes elle yazar | başlık dosyası okunmuyor | başlıktan üreten ayrı araç; `extern`'den hemen sonra |
| Herkes aynı sarmalayıcıyı yeniden yazar | paylaşma yolu yok (paket yöneticisi planda değil) | 8. bölüm |
| `extern` export edilemediği için her kütüphaneye sarmalayıcı şart | kararın bilinen bedeli | iyi tarafı: tehlikeli kod tek dosyada durur |
| C'nin başlattığı thread saQut'u geri çağırır (SDL ses) | runtime kendini yığın adresinden bulur, yabancı yığında çöp okur | ilk sürümde yasak, açık iletiyle |
| Sinyal ve `fork` kullanan kütüphaneler | runtime'ın kendi yakalayıcılarıyla çakışır | belgede uyarı, SQLite ve SDL ile sınama |

## 4. Green thread ayarları

- **Bugün geliştiricide:** `setMaxRunning`, `setPreemption`, `cpuCount`, `yieldNow`; ortamda `SAQUT_WORKERS`.
- **Gömülü duranlar** (`runtime/config.h`): yığın 256 KiB, sıra değiştirme 10 ms, **dosya işi için 2 OS thread'i**, ad
  çözme için 4, HTTP süreleri (bir kısmı seçenekle değişir).
- **Ölçü:** 100 000 bekleyen thread 990 MB, thread başına ~10 KB. Sınır `vm.max_map_count / 3`: eski Ubuntu
  varsayılanında (65530) yaklaşık 21 700 thread.
- **Dert çıkaracak olan:** 2'lik dosya havuzu (koddan okundu, denenmedi). Ağ diskinde iki yavaş okuma bütün programın dosya işini durdurur.
- **Öneri:** çok ayar eklemeyelim (Java'nın yüzlerce GC ayarı kimsenin ayarlayamadığı bir şeye döndü). Ayar yerine
  **görmek** eksik: "şu an kaç thread var, hangisi nerede bekliyor" diyen bir liste. İkinci sırada yığın boyu.

## 5. Hata alışkanlığı: `catch` neden yazılmadı?

- Denemede yazılan JSON kütüphanesi: 11 `?`, 4 `??`, 0 `catch`. Bunlar **panic değil**, geri dönen `Error`; `main` de
  `?` kullanamaz, derleyici orada karşılamaya zorlar. Bizim std de öyle: `toml` 46 `?` ile 6 `catch`, `xml` 44 ile 0.
  Ayrıştırıcı için doğru yazım budur.
- **Gerçek dert başka:** hata iki kat yukarı çıkınca elde yalnız `readFile "/yok/ayar.toml": No such file` kalıyor.
  Hangi iş için okunduğu, hangi satırdan geçtiği yok. `?` yazmak bedava, bağlam eklemek zahmetli; insanlar bedava olanı
  yazar. Go'daki `if err != nil { return err }` alışkanlığı aynı yerden doğdu.
- İkinci kötü alışkanlık: `indexOf(x) ?? -1`, yani "yok"u gizli bir sayıya çevirmek.

| Seçenek | İyi | Kötü |
|---|---|---|
| Java gibi `try`/`throw` | tanıdık | hangi satırın kaçtığı görünmez; kaynak ve sahiplik kuralları gizli çıkışlarla karmaşıklaşır. **Önermiyorum** |
| `try { a()?; b()?; } catch e { … }` bloğu | beş `?`'yi tek yerde karşılar; gizli çıkış yok, `?` görünür kalır | yeni yapı; `?` blok içinde fonksiyondan değil bloktan çıkar, öğretilmeli |
| Bağlam ekleme: `a()? "ayarlar okunurken"` | tembelin de yazacağı kadar kısa | yeni yazım |
| `Error` geçtiği yerleri tutsun | hiçbir şey yazmadan iz çıkar | hata yolu biraz pahalanır |

**Öneri:** önce `Error`'a `code` ve geçtiği yerler, sonra `try` bloğu (`try` sözcüğü zaten ayrıldı).

## 6. Derleme zamanı, parçalara bölme, çıktı biçimleri

**Derleme sırasında kod çalıştırma ve üretme.** Mümkün: JIT elimizde. Zig'in en sevilen yanı, C++'ın en pahalı yanı.
Belaları: editör her tuşta o kodu çalıştırmak zorunda; derleme dosya ve ağ okuyabilirse güvenlik ve "bende çalışıyor"
derdi doğar; hata iletileri üretilmiş kodu gösterir. **Öneri:** makro değil; dosyaya ve ağa dokunamayan "bu sabiti
derlerken hesapla". Her tip için kod üretme ihtiyacını `serialize` gibi yerleşikler karşılasın.

**Hot reload.** Kullanıcı daha önce plandan çıkardı, sorduğu için cevabı: mümkün, ama `-O3` fonksiyonları birbirine
gömdüğü için her çağrı araya bir atlama ister, struct'ın alanı değişince canlı veri bozulur, bekleyen thread'ler eski
kodda kalır. **Öneri:** onun yerine "dosya değişince yeniden başlat"; derlenmiş std önbelleğiyle birlikte hızlı olur.

**Tek programa mı, parçalara mı?** Bugün bütün kod tek parça derlenir, tek dosya çıkar; yanında başka dosya yazılmaz.

| Çıktı | Ne ister | Değer |
|---|---|---|
| Derlenmiş std önbelleği | parçaları ayrı derlemek; std fonksiyonları kullanıcının koduna gömülemez, önce ölçülür | **en yüksek**: her `run` hızlanır |
| `.so` (C, Python, PHP saQut'u çağırsın) | C'ye açılan fonksiyon yazımı, `main`'siz başlatma, panic'in çağıranı öldürmemesi, tek runtime | yüksek; FFI'nin tersi, ondan sonra |
| `.o` / `.a` | kod var (`SAQUT_KEEP_OBJ`), runtime ile bağlamayı anlatmak gerek | düşük |
| Birkaç programa bölmek | `main`'i olan her dosya bugün de ayrı program | kod gerekmez |
| Eklenti `.so` (saQut, saQut'u yüklesin) | iki parçada aynı tipin eşleşmesi, sürüm uyumu | düşük; Go'nun `plugin`'i bu yüzden az kullanılır |
| WebAssembly | runtime Linux'a bağlı (epoll, mmap, elle yazılmış yığın geçişi); thread'ler baştan | şimdi değil |

"System-up XML" sözünden neyin kastedildiğinden emin değilim. Program yanında bir açıklama dosyası (içindeki sürümler,
gereken kütüphaneler) ise bugün yok; FFI ile anlam kazanır, `build`'in listesiyle birlikte yazılabilir.

## 7. Başka frontend, başka backend

- **Başka frontend: bugün de mümkün.** HeavyIR metin olarak yazılıp okunuyor (`.hir`), kendi denetçisi var. Bedeli:
  sayaç artırma ve azaltmayı o frontend doğru yerleştirmek zorunda. Yararı küçük: `.hir` biçimine uyum sözü vermeyelim.
- **Başka backend:** LLVM'e bağımlı kod sınırlı: `compiler`, `heavyir`, `lightir`, `runtime`, `driver` klasörlerinde LLVM
  başlığı yok; `backend` (4 100 satır), hata ayıklayıcının 4 dosyası ve birkaç yardımcı var. Yani yol açık.
  Ama iki backend iki kat bakım, iki kat hata demek. Tek gerekçe derleme hızı olurdu; onu LLVM'in kendi `-O0`'ı büyük
  ölçüde veriyor (`config` 4,4 s → 1,1 s, `wordfreq` 1,6 s → 0,34 s). **Öneri: hayır.**

## 8. Dil büyüdükçe

Satırlar: C++ tarafı ~78 000 (17 400'ü runtime), std 17 000 saQut, testler 61 000. En uzun kaynak dosya
1 586 satır; tek dosyaya yığılma yok. Asıl risk dosya boyu değil, **özelliklerin çarpışması**:

- Son büyük hatalar tek özellikten değil, ikisinin kesişmesinden çıktı: sahiplik × panic (açılırken ölen thread'in
  soketi), `catch` × argüman değerlendirme, sayaç × çok çekirdek. Her yeni özellik hepsiyle kesişir.
- Thread'e veri vermenin sözcükleri: `move copy share shared weak channel mutex lock atomic`. Yeni başlayan için dilin en
  dik yeri burası; `extern` buna `handle` ve belki `borrowed` ekler.
- Derleyici bazı std tiplerini adıyla biliyor (`check/Serializable.cpp` listesi). Büyürse std eklemek derleyici işi olur.
- 166 karar tek dosyada. Yeni gelen biri için okunamaz; konuya göre bölmek gerekecek.

**En büyük engel (görüşüm):** teknik olan derleme süresi. Ama daha büyüğü, dili yazanlar dışında **kimsenin gerçek bir
program yazmamış** olması ve yazılanı **paylaşmanın yolunun olmaması**. FFI kütüphane açığını kapatır, paylaşma açığını
kapatmaz. Paket yöneticisi şart değil; "şu git adresindeki modülü import et" bile yeter. Kullanıcının kararıdır.

## 9. LLVM'de hazır olup kullanmadıklarımız

| Özellik | Bize ne verir | Zorluk |
|---|---|---|
| Aynı fonksiyonun birkaç işlemciye göre derlenmesi | 1. bölümdeki derdi hız kaybetmeden çözer | orta |
| Test kapsamı ölçümü | "testlerin bu satıra uğramadı" | orta |
| Gerçek çalışmaya göre iyileştirme (PGO) | sık koşan yolu hızlandırır; profiler'ımız var | orta |
| Fuzzing desteği | ayrıştırıcıları rastgele veriyle sınama | orta |
| Fonksiyonları ilk çağrıda derleme (ORC) | `run`'da kullanılmayan yol hiç derlenmez | orta; green thread'ler aynı anda ilk çağrıyı yaparsa dikkat |

## 10. Sıra önerisi

1. **2.0'dan önce:** ortak işlemci hedefi; `Error.code` kararı.
2. **FFI'den önce karar:** C için büyük yığın, `libstdc++`, gereken kütüphanelerin listelenmesi.
3. **2.1:** derlenmiş std önbelleği, `try` bloğu, thread listesi.
4. **Sonra:** `.so` üretme, başlıktan imza üretme, modül paylaşma.
