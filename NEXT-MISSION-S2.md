# GÖREV S-2: thread'leri çekirdeklere dağıtma

Önce oku: `CLAUDE.md`, `docs/STYLE.md`, `DECISIONS.md` K-120, K-121, K-124, K-125, `docs/ADR.md` ADR-8 ve **ADR-9** (tasarım orada; burada tekrarlanmaz).
Rapor `REPORT-T.md` sonuna "FAZ S-2" olarak yazılır. Issue #321. Push yok, `git add` yalnız dosya yolu ile. Alt ajan açma.
`pseudo/threads/16-send-field.sqt` kullanıcınındır; dokunma. `git stash`'i kullanma.

Fazlar sırayla yapılır, her faz ayrı commit(ler)dir ve bir sonrakine bütün testler yeşilken geçilir. Faz arasında onay bekleme.

## S-2a: S-1b'nin kalanları (tek OS thread)
1. K-125/2: ödünç değer iletisi `share` önermesin (kod ve sözde kod beklentileri uyumlu olsun).
2. K-125/4: geri çağrı parametresi sahipli; `send(v)`, `move v` geçerli, sonrası kullanım derleme hatası.
3. K-125/5: `onMessage` lambda'sı `this`, for-each değişkeni ve geç başlatılan yereli yakalayabilsin; başka (kaçmayan) lambdanın da yakaladığı değişken aynı kutuyu kullansın. `lock` değişkeni yakalamak hata kalır. Genel lambda'da `this` kısıtı değişmez.
4. K-125/6: `for (...) { spawn w(share t); }` geçerli (bugün "shared on some path only" hatası). `t`'ye dondurulmadan önce yazılıp döngü dönünce tekrar yazılması hata kalır.

## S-2b: yığın green thread'e (hâlâ tek OS thread)
ADR-9/1, 2, 3, 4, 9, 10. Üretilen kod epoch'u thread kaydından okur (`preempt` gibi). `allocFor` çalışan yığını kullanır.
- Kırma testleri: A ayırır B bırakır (küçük, büyük, string, dizi verisi); gönderen thread alıcı bırakmadan biter; değer gidip geri döner; taşınmış döngülü graf alıcıda çöp olur ve toplanır; taşınmış aday normal yoldan ölür; gönderen, alıcı değeri tutarken toplama yapar; taşınan nesneye weak; panic'le ölen thread'in belleği (1000 kez spawn + panic: canlı ayırma sınırlı kalır).
- **Kapı:** 22 thread'siz bench, `9436c45` Release'e göre, `taskset -c 2`, dönüşümlü 9 koşu medyanı. Herhangi biri %3'ü aşarsa nedenini bul; düzelmezse ölçümle **dur** ve raporla.

## S-2c
`NEXT-MISSION-S2C.md` (bitti), sonra `NEXT-MISSION-S2C2.md` (düzeltmeler; bitmeden S-2d başlamaz).

## S-2d
`NEXT-MISSION-S2D.md` (ayrı görev).

## S-2e: yarış denetimi ve bench
0. **Thread panic satırı (K-128), ilk iş.** `panic: array index out of bounds at a.sqt:3:12 (thread spawned at a.sqt:20:5)`; sürüm ve `--debug`'da aynı.
   - Doğduğu yer thread kaydında durur: derleyicinin ürettiği sabit konuma bir işaretçi, spawn başına tek yazma, ayırma yok. İç içe spawn'da thread'i doğrudan başlatan `spawn` yazılır.
   - Spawn edilmiş thread'in `onMessage` geri çağrısı panic'lerse o thread'in `spawn`'ı yazılır. Ana thread'in panic satırı ve çıkış kodu değişmez.
   - Yığın taşmasında yer bugün `<unknown>:0:0`; satır yine yazılır, doğduğu yer bilinir.
   - Satır tek yazma çağrısıyla çıkar: aynı anda ölen thread'lerin satırları karışmaz.
   - Testler (1 ve 4 işçi, sürüm ve `--debug`): sınır dışı erişim, iç içe spawn, aynı fonksiyonu başlatan iki ayrı `spawn`, geri çağrı, yığın taşması, zehirli mutex, aynı anda ölen 100 thread (100 tam satır); çıkış kodu 0 kalır, öbür thread'ler biter. "Hiçbir şey yazılmaz" bekleyen eski test varsa K-128'e göre güncellenir ve raporda adı verilir.
1. TSan derlemesi: runtime `-fsanitize=thread`, JIT modülüne LLVM `ThreadSanitizerPass`, geçişlerde `__tsan_switch_to_fiber`. Bütün `thread_*` testleri uyarısız. Bilerek konmuş yarış (mutasyon) yakalanıyor olmalı; yoksa araç bir şey denetlemiyordur.
2. `bench/par_*.sqt` ve `scripts/scale_bench.py`: 1/2/4/8 thread ile (a) ayırmasız hesap, (b) ağaç kur/yık, (c) kanal boru hattı, (d) `shared` okuma, (e) mutex ve atomic çekişmesi, (f) spawn + bitiş maliyeti. Hedef: (a) ve (b) 4 thread'de ≥ 3,5×. Tutmazsa darboğazı `perf` ile bul, açıkça yaz.
3. S-2b kapısı ve `scripts/send_bench.py` yeniden.
4. Yeni mutasyonlar (211'den) tek tek.

## S-2f: panic'te yerel değişkenlerin tuttukları (deneme; S-2d ve S-2e'den sonra)
Bugün ölen thread'in yalnız yerel değişkende tuttuğu kanal, mutex, atomic, `share` ve taşınmış değer referansları sızıyor (K-127). `share`'de verinin tamamı
kalıyor: 400 KB'lık dizi 100 kez paylaşılıp alan thread'ler panic'letilince 78 MB yerine 117 MB. Kullanıcı şu yöntemin denenmesini onayladı (2026-12-22):
- Derleyici, tipi bunlardan olan (ya da içinde taşıyan) yerellerin ve sahipli geçici sonuçların **yerini** thread kaydındaki bir zincire bağlar: fonksiyon
  girişinde bir kez ekler, çıkışta çıkarır. Boşaltılan yer null'dur. Thread ölünce zincir gezilir, dolu yerler bırakılır. Ödünç (borrowed) değer bırakılmaz.
- Sayaç işlemlerine yük binmez. Böyle yereli olmayan fonksiyonun üretilen kodu **aynı** kalır (LLVM `diff` ile kanıt).
- Taşınmış struct/dizi yerellerinin de zincire girmesi tipten anlaşılamaz (aynı tip normal de kullanılır): bedelini ayrı ölç, ayrı karar ver.
- Ölçüm: thread'siz bench'ler (en çok +%3), `par_shared`, `par_pipeline`, `lock_pair`, `atomic_add`, paylaşılan ağaçta özyinelemeli gezinme; önce/sonra.
- Kırma: iç içe fonksiyon, erken `return`, döngüde yeniden atama, taşınan yerel (çift bırakma olmamalı), çağrı argümanındaki geçici, yığın taşması, `lock` içinde
  panic, geri çağrı grubu. ASan ve 1/4 işçi.
- Sonuç iyiyse K-127 sınırı kalkar; değilse kod alınmaz, sayılar rapora yazılır.

## Rapor kuralları
- Makineyi `lscpu`'dan **al, elle yazma** (S-1 ve S-1b raporlarında yanlış işlemci yazılmıştı; makine i5-10200H, 4 fiziksel / 8 mantıksal çekirdek).
- Her sayı koşulmuş komutun çıktısıdır. Koşulmayan şey "koşulmadı" diye yazılır. Test sayıları normal / ASan / TSan ayrı.
- Dil yazımı ya da davranışı değiştirmek gerekiyorsa uygulama, soru yaz ve o maddeyi atlayıp sürdür.
