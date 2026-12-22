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

## S-2c: gerçek paylaşım ilkelleri (hâlâ tek OS thread)
ADR-9/5, 6, 7. `isHandle` ad taraması kalkar, TypeDesc bayrağı gelir (sürüm artar). `std/channel.sqt` ve `std/sync.sqt` sınıfları C++'a taşınır; dil davranışı, iletiler ve mevcut testler aynen kalır.
- `copy` donmuş grafı yazılabilir kopyalar. Donmuş graftan alınan string grubu yaşatır.
- `share` koşullu dalda bir kez yapılmışsa sonraki `share` serbesttir (dondurma tekrarlanabilir): `if (c) { spawn w(share t); } spawn w(share t);` derlenir, sonrasında `t` kesin donmuştur. "Shared on some path only" hatası yalnız **yazmada** (ve `move`/sahiplik isteyen kullanımda) kalır.
- Kanal/mutex/atomic runtime nesnesi olunca `rt_cc_candidate`'taki sayfa sahibi denetimi gereksizleşir; kaldır (başka thread'in TAŞINMAMIŞ nesnesi kalmıyor), bunu `gChecks` altında doğrula.
- Panic temizliği (ADR-9/10) bu fazdadır. Bugün panic'le ölen thread'in nesneleri sızıyor (ASan: taşan yığında 4048 blok); 1000 spawn + panic testinde canlı sayacı 0 ve bellek sabit olmalı.
- Kırma testleri: donmuş döngü; donmuş grafın yalnız iç düğümü ya da string'i kalır; kilit altında döngülü yapı, iç içe kilitte aday; kilitten çıkan string, sahibi değiştikten sonra okunur; döngüyle `share`.

S-2c bitişinde S-2b kapısını yeniden koş (`scripts/gate_bench.py`, eski ikili `9436c45`): > %3 varsa önce `perf annotate` ile sıcak yolu kısalt, "tasarımın bedeli" deme; ancak denenmiş en az iki düzeltmeden sonra dur.

## S-2d: M:N zamanlayıcı
ADR-9/8. `setMaxRunning` işçi sayısını değiştirir (ana thread hariç). `SAQUT_SCHED_SEED` tek işçiyle koşar.
- Dikkat: park ile unpark yarışı; bağlamı saklanmadan başka işçide çalıştırma; işçi başına `sigaltstack`; bağlam değişimi boyunca saklanan `thread_local` adresi; `gStacks` ve yığın havuzu; geri çağrı batonu; sleeper'lar; kilitlenme tanısının yanlış alarm vermemesi; `print` satırlarının karışmaması; ASan fiber'ları.
- Testler çekirdek sayısından bağımsız olmalı: çıktı sırası garanti olmayan mevcut test varsa **gevşetme**, raporda adıyla sor.
- Bütün thread testleri işçi 1, 2 ve 8 ile, yük testleri (200 thread × 1000 mesaj, kapasite 0; 200 × 1000 mutex/atomic; 10 bin kısa thread) 50'şer kez.

## S-2e: yarış denetimi ve bench
1. TSan derlemesi: runtime `-fsanitize=thread`, JIT modülüne LLVM `ThreadSanitizerPass`, geçişlerde `__tsan_switch_to_fiber`. Bütün `thread_*` testleri uyarısız. Bilerek konmuş yarış (mutasyon) yakalanıyor olmalı; yoksa araç bir şey denetlemiyordur.
2. `bench/par_*.sqt` ve `scripts/scale_bench.py`: 1/2/4/8 thread ile (a) ayırmasız hesap, (b) ağaç kur/yık, (c) kanal boru hattı, (d) `shared` okuma, (e) mutex ve atomic çekişmesi, (f) spawn + bitiş maliyeti. Hedef: (a) ve (b) 4 thread'de ≥ 3,5×. Tutmazsa darboğazı `perf` ile bul, açıkça yaz.
3. S-2b kapısı ve `scripts/send_bench.py` yeniden.
4. Yeni mutasyonlar (211'den) tek tek.

## Rapor kuralları
- Makineyi `lscpu`'dan **al, elle yazma** (S-1 ve S-1b raporlarında yanlış işlemci yazılmıştı; makine i5-10200H, 4 fiziksel / 8 mantıksal çekirdek).
- Her sayı koşulmuş komutun çıktısıdır. Koşulmayan şey "koşulmadı" diye yazılır. Test sayıları normal / ASan / TSan ayrı.
- Dil yazımı ya da davranışı değiştirmek gerekiyorsa uygulama, soru yaz ve o maddeyi atlayıp sürdür.
