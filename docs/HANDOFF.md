# HANDOFF: saQut v2 derleyicisi

> Bu dosya `Handoff.txt`, `frontend0.md`, `frontend1.md`, `heavyir-*.md`, `debug-work.md`, `PARKING.md`,
> `open-questions.md` kaynaklarından derlendi (2026-12-14). Yeni bilgi eklenmedi. Kaynaklar arasındaki
> çelişkiler silinmedi, `CONFLICTS.md`'de duruyor; orada karar verilene kadar bu dosya kaynak sözüyle yazıldı.
> Ayrıntılı teknik model: `ARCHITECTURE.md`. Açık sorular: `open-questions.md`. Ertelenenler: `PARKING.md`.

## 1. Kim, nasıl çalışıyoruz

- Sahibi: saQut. v1 (C++ VM + MIR-JIT) saQut'un işi.
- Kodu yerel Claude Code ajanı (Sonnet) yazar; tasarım kararları sohbette verilir.
- Fikir istendiğinde prompt yazılmaz, sadece konuşulur; prompt açıkça istenince yazılır.
- Prompt kuralları: ajan her şeyi yazar, soruları sonda toplar, her adımda durmaz; küçük kararda katı
  olanı seçer, büyük kararı (yeni komut, yeni tip, sözleşme değişikliği) soru olarak getirir; her alt adımda
  rapora `SON DURUM` satırı yazar; test atlamaz, stub yazmaz, mevcut testi gevşetmez; her adımda normal +
  ASan + mutasyon betiği koşar.
- Repo: `github.com/saqutlang/saqut` (public). v2 `v2` dalında, geri dönüş etiketi `v2.0.0-alpha` (30d63de, frontend0'lı).
- İletişim GitHub issue'larında yürür: iş = issue gövdesi (ajan promptu), rapor = issue yorumu. Genel durum: pinli takip issue'su #306. Belgeler `docs/` altında repoda.
- Docs sitesi: saqut.com ← `github.com/saqutlang/saqut-docs` (v1'de zayıftı, ileride ele alınacak).
- Notlar: lisansı MIT'e çevirmek düşünülüyor (karar değil); README sonra düzeltilecek.

## 2. Konumlandırma

saQut v2: "Linux'un C#'ı, C++'ın kardeşi". C++ ile not defteri, parser veya dil yazacak kişi bizi seçsin.
Hız, bellek kontrolü, belirleyicilik var; pointer, UB, elle bellek yönetimi yok. Geniş stdlib (json, date,
xml), hızlı prototipleme. Sihir yok, her şey geliştiricinin kontrolünde. Python/JS değil.

## 3. Mimari (özet)

```
Frontend (.sqt) → HeavyIR (.hir) → LightIR (.lir) → LLVM IR → native (JIT: ORC, AOT: object + libsaqutrt.a)
```

- **Backend kalıcı, frontend geçici.** Karar değişikliklerinin çoğu frontend'de olur.
- **LightIR:** LLVM IR'ın SSA'sız, phi'siz alt kümesi. `$değişken` + blok-yerel `%geçici`. SSA'yı mem2reg kurar.
- **HeavyIR:** aynı CFG modeli; tipler ilkel, struct (değer), obj (RC'li ref), string, `array<T>`, `opt<T>`, fn.
  Sınıf/generic/closure yok, frontend desugar eder. Retain/release açık komut.
- **Runtime:** C/C++; ileride bitcode olarak gömülüp satır içine alınması planlanıyor.
- Ayrıntı: `ARCHITECTURE.md`.

## 4. KAPANMIŞ KARARLAR

Yeniden açılmaz. Kaynak: `Handoff.txt` (H), `heavyir-*.md` (L/O), `frontend1.md` turunu başlatan prompt (F1), proje sohbeti 2026-12-14 (S).

**Mimari ve IR**
1. Katmanlar: Frontend → HeavyIR → LightIR → LLVM. Backend'e kavram değil mekanizma eklenir. (H)
2. LightIR: SSA'sız/phi'siz LLVM alt kümesi, tipler açık, parser çıkarım yapmaz. (H)
3. HeavyIR'da sınıf, generic, closure yok; frontend desugar eder. (H)
4. `opt<T>` null olabilen tek tip; düz obj/string/array asla null değil. (H, L)
5. string: değiştirilemez, UTF-8, NUL sonlu (NUL `len`'e sayılmaz). (H, debug-work)

**Bellek**
6. Açık retain/release (Swift SIL modeli), atomik değil. Backend RC eklemez/silmez (rc-opt hariç, aşağıda). (H, O)
7. İteratif drop: `rc` alanı ölü listesi olarak yeniden kullanılır. (H, L)
8. Heap başlığı `{rc, desc}`; `desc` sürümlü, salt okunur tip tanımlayıcısı. (H, L)
9. `docs/heavyir-ownership.md` sahiplik için tek doğruluk kaynağı; her komutun tabloda satırı olmak zorunda (test). (F1, O)
10. Geç başlatma: `var T $x = uninit` + `init`, verifier'da kesin atama analizi. (F1)
11. `array_new_zero`: sadece sıfırın geçerli olduğu tiplerde; `new Node[n]` derleme hatası. (F1)
12. RC optimizasyonu HeavyIR'da `rc-opt` geçişi olarak yaşar (bugün: blok içi, Kural A/B). (F1, L)

**Güvenlik ve hata**
13. Taşma, sıfıra bölme, sınır aşımı, daraltma taşması panic verir; kapatılamaz (`*_wrap` açık istisna). (H, L)
    — **2026-12-17 değişti:** `as` dönüşümü panic vermez (daraltma alt bitleri alır, double kesri atar); ayrıntı `LANGUAGE.md` §3.
14. Panic kurtarılamaz (unwinding yok). Hata modeli: Result + panic. (H)

**Debug**
15. SrcLoc tüm katmanlarda taşınır. Debug etiketleri semantikten ayrı satırlar; görünen tür serbest metin. (H, debug-work)
16. DWARF hem JIT (ORC GDB JIT arayüzü) hem AOT'de; tipler `saqut::` ad alanında; `.saqut_debug` bölümü. (H)
17. lldb ve llvm-dwarfdump test bağımlılığı zorunlu: yoksa test FAIL, atlanmaz. (debug-work)

**Gelecek yönü (karar verildi, uygulanmadı)**
18. Şimdilik tek thread. Gelecekte M:N zamanlayıcı (G/M/P, kooperatif, sabit mmap stack, chan ile move,
    `shared<T>` atomik RC). (H) — 2026-12-14'te #28–#33 ile ayrıntılandırıldı (C4 kapandı).
19. I/O: io_uring + epoll yedeği; API senkron görünür, async/await renklenmesi yok. (H)
20. C FFI birinci sınıf; C++ birlikte çalışma hedef değil. Crypto/TLS: OpenSSL veya libsodium sarmalanır. (H)
21. Yerleşik derleme ve paket aracı (cargo gibi). (H)
22. `saqut dap`: liblldb SB API üzerinde; sınıflar DWARF `class_type`. (H)

**Süreç**
23. Bir özellik ancak hedef programlardan biri onsuz yazılamıyorsa eklenir. Fikirler `PARKING.md`'ye. (H)
24. frontend0 atılacak; kalıcı frontend ayrı yazılacak. (H) — #26 ile öne çekildi.

### 2026-12-14 proje sohbetinde alınan kararlar (S)

**Hedef ve süreç**
25. Tek performans referansı `bench/sort5000.*`. Performans iddiası bench dosyası + makine + komutla raporlanır.
    `Handoff.txt`'teki eski sayılar (54,5 / 34 / 720 ms) "eski ölçüm"dür. (C1 kapandı)
26. frontend0 **komple silinir**; fixture saklanmaz (HIR değişecek). Backend'in elle yazılmış HIR testleri kalır.
27. Hedef: OOP + generics, hız odaklı sistem dili. JIT; ileride AOT/wasm. Derleme hızı önemsiz; çalışma hızı ve
    kararlılık öncelikli.
28. Kod stili `docs/STYLE.md` zorunlu.

**Eşzamanlılık** (C4 kapandı)
29. Isolate modeli; normal RC atomik değil. Async Go tarzı green thread, renklenme yok. v2.0: tek OS thread +
    green thread'ler; I/O ve FFI ayrı OS-thread havuzunda.
30. Thread'ler arası gönderim, gönderim anında seçilen 4 açık seçenekle: **move** (rwx; backend'de `rc == 1`
    kontrol opcode'u), **copy** (derin kopya), **share** (rx; ulaşılabilir grafik derin dondurulur, başlık bayrağı,
    atomik RC, donmuşa yazma panic), **`mutex<T>`** (tip, kilit). Engelsiz paylaşım yok.
31. Frontend move-sonrası kullanımı statik yakalar; yakalayabildiği her şey derleme hatası.
32. Zamanlayıcı: tek OS thread'de FIFO kuyruk + boşta io_uring yoklama, asm context switch; döngü geri dönüşlerinde
    `safepoint` opcode'u (sayaç + yield).
33. Blocking FFI: keyword yok; Go tarzı syscall bayrağı + sysmon devri.
34. Stack: green thread başına büyük sanal mmap rezervasyonu + guard page; taşmada panic.

**Host sınırı** (v1 dersleri: `docs/research/v1-callhost.md`)
35. Üç HIR opcode'u: `call_intrinsic` (LLVM intrinsic), `call_runtime` (bitcode gömülü C++ runtime; hata kanalı yok,
    sadece panic; inline edilebilir), `call_foreign` (C FFI; C dönüşü/errno'yu saQut stdlib sarmalayıcısı `Result`'a çevirir).
36. Stdlib (dosya, ağ, env) saQut'ta, FFI üzerinden yazılır.
37. Kayıt tek yerde, saQut tarafında: `native fn ... = intrinsic | rt "..."`; tipli imza, genel thunk/boxing yok.
    Yeni fonksiyon = 1 C++ fonksiyonu + 1 bildirim satırı.
38. OOP host tipleri: `native class` opak handle; desc'te drop fonksiyonu.

**Bellek**
39. RC iyileştirme sırası: önce borrow parametre varsayılanı, sonra Perceus tarzı reuse.
40. Döngüsel referanslar için `weak T`. `collect_cycles()` PARKING'de.
    — **2026-12-17 değişti:** `weak` yok; kendine referans yalnız `opt<T>` ile, döngü belgelenmiş sızıntı (`LANGUAGE.md` 7.4).

**OOP ve dil**
41. Generics: monomorphization, frontend üretir; backend'de generic yok.
42. Tekli kalıtım + interface (C# modeli). Backend sınıf/OOP bilmez: tip kesinse frontend doğrudan çağrı üretir,
    değilse desc'teki fn pointer tablosu + `call_indirect`. Yeni OOP opcode'u yok.
    — **2026-12-18 netleşti (#309):** HIR'a OOP kavramı değil, kavramsız tablo mekanizması girdi: düzen öneki, `fntable`,
    `anyobj<T>`, `obj_view` / `anyobj_from` / `call_table` (dolaylı çağrı tek komutta). Anlam ve kurallar frontend'de
    (`heavyir-lowering.md` "Fonksiyon tabloları").
43. `fn` tipi birinci sınıf pointer, yakalama taşımaz; closure frontend'de struct + fn olarak desugar edilir.
    — **değişti (#309 tur 4, tur 8):** lambda yalnız çağrı argümanı olarak yerinde oluşur, saklanamaz, dış yerelleri doğrudan kullanır (`LANGUAGE.md` §5).
44. Frontend kütüphane olarak yazılır; LSP ile derleyici aynı kodu kullanır; parse hata toleranslı.

**Modüller**
45. Önişlemci yok. Dosya = modül; `import`/`export`, varsayılan private.
46. Parse dosya başına bir kez (sürücü + önbellek), sonra bağımlılık sırasıyla çözümleme. Döngüsel import serbest;
    global başlatıcıların bağımlılık grafiğinde döngü derleme hatası.
47. Üst seviye serbest kod yalnızca giriş dosyasında (C# 9); diğer modüller sadece bildirim içerir.

**Tip kuralları (kalıcı frontend, 2026-12-14)**
48. Struct'lar nominal: aynı alanlara sahip farklı struct'lar birbirine atanamaz (derleme hatası); açık dönüşüm gerekir.
49. enum→int yalnız açık `as` ile. Örtük enum↔int dönüşümü yok.
50. int→enum kontrollüdür ve `Result` döner (geçersiz değer hata).

### 2026-12-17 (tur 8)

51. Dilin yazım ve anlam kararlarının toplu, güncel metni `docs/LANGUAGE.md`'dir (#309 turları 1–7 + tur 8). Örnek programlar `pseudo/`.

## 5. Mevcut durum (2026-12-14)

**Bitti:**
- Backend: LightIR, HeavyIR (verifier, parser/printer, indirgeme), TypeDesc, iteratif drop, DWARF (JIT+AOT), lldb testleri.
- frontend0 + frontend1 turları tamamlandı; frontend0 #307 ile silindi (geri dönüş: `v2.0.0-alpha`). Eski raporlar
  `docs/reports/` altında tarihî kayıt olarak durur.
- HeavyIR Builder API'si (`src/heavyir/Builder.h`, #310): `.hir` ayrıştırıcısı IR'ı yalnız Builder ile kurar; frontend de aynısını kullanacak.
- Son test sayıları (normal ve ASan): LightIR 15, HeavyIR 331, Builder 149, debug 93; rc-opt mutasyonu 5/5, Builder mutasyonu 16/16.
  (Silinmeden önce: sqt 140, frontend0 RC mutasyonu 12/12.)
- `docs/STYLE.md` yazıldı; `docs/research/v1-callhost.md` (v1 host çağrısı araştırması) yazıldı.
- v2 `v2` dalına push edildi (`v2.0.0-alpha` = 30d63de, ls-remote ile doğrulandı).

**Hedefi tutmayanlar (frontend1'den, hâlâ geçerli):**
- rc-opt sort farkını kapatmadı (≈ +95%, `bench/sort5000.*`). Yön #39 ile belirlendi.
- `uninit` iç kapsamda kullanılamıyor (open-questions Q1).

**Sıradaki:** kalıcı frontend. Yol haritası ve issue'lar saQut ile konuşularak belirlenecek. Dikkat: frontend kaynaklı
RC hatalarını yakalayan test şu an yok; kalıcı frontend kabul şartı 12 mutasyonun hepsinin yakalanmasıdır (open-questions Q11).

## 6. Kaçınılacak tuzaklar

- Backend'in hiç bitmemesi.
- Zor işlerin sessizce frontend'e itilmesi.
- Her gün başka bir katmana zıplamak.
