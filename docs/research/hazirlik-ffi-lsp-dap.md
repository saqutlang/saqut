# FFI, LSP ve DAP hazırlığı (2026-12-22)

Üç salt okuma incelemesinin özeti. Kararlar `DECISIONS.md`'de (K-129, K-132); burası uygulama notudur.

## FFI
FFI planı (ajan raporu 2026-12-22, d08499f; tam rapor oturum kaydında). Mimar kararları (geri alınabilir):
- İlk sürüm düz extern "C" sembol (bitcode yok, clang bağımlılığı doğardı); matematik LLVM intrinsic.
- Bildirim std/<modül>.sqt içinde; derlemede üretici: C prototip başlığı + {sembol, adres} tablosu; imza uyuşmazlığı derleme hatası, eksik gövde link hatası.
- C++ yalnız skaler ve heap işaretçisi görür; argüman ödünç, referans dönüş +1; opt<skaler>/Result sınırdan geçmez, std sarmalayıcısı kurar. Hata kodu thread kaydında. Panic yalnız kilit/kaynak almadan önce, havuzda panic ve rt_new yok.
- Her gövde stackHeadroom(); ağır iş havuzda; stdin için ayrı tek OS thread (iki readLine havuzu doldurur).
- Result<void> eklenir; bozuk UTF-8 metin olduğu gibi taşınır (as string zaten doğrulamıyor); removeDirectory yalnız boş dizin, özyinelemeli silme ayrı removeAll; exit çıktıyı boşaltır ve hemen biter; date ertelendi, nowMillis var.
Adımlar: 0 rt_* tek liste 1 gövdesiz bildirim 2 üretici + pid/version/isTTY (bool/byte ABI testi) 3 string 4 hata->Result 5 havuz 6 fs+stdin 7 math/path/random/exit. V1: 78 bildirim.
KULLANICI ONAYI 2026-12-22: dört davranış evet; string sınırda olduğu gibi (çevirme/doğrulama yok); readFile -> byte[]; utf8/latin1 encode/decode ayrı fonksiyonlar. Havuz sabit sayıda OS thread + kuyruk (config.h kBlockingThreads), iş sayısıyla büyümez.
KULLANICI 2026-12-22 13:56: ağdan önce dosya sistemi, OS bilgisi, SÜREÇ (aç, kapat, girdi/çıktısını akışla alıp ver). Dış haberler (ağ isteği, Ctrl+C, Enter, dosya değişti) yoklama döngüsüyle değil green thread uyandırarak. Yeni tip mi kanal mı AÇIK.
MİMAR YÖNÜ: hazır olma beklemesi (boru, pidfd, signalfd, inotify, soket, tty/boru stdin) havuzda değil tek epoll bekçisinde; green thread park eder. Havuz (2) yalnız normal dosya + stat vb. (epoll normal dosyayı izleyemez). stdin'e ayrı thread GEREKMEZ (dosyaya yönlendirilmişse havuz). Olay = kanal; bayt akışı = read/write'lı tip. Kilitlenme tanısı dış beklemeyi saymalı. FFI'den önce süreç yüzeyi örnekle kullanıcıya onaylatılır.
KULLANICI 2026-12-22 14:09: kanala `length` ve `capacity` (salt okunur alan); trySend YOK; send dolu kanalda uyumaya devam eder. DECISIONS'a yazılacak.

## LSP
LSP planı (ajan raporu 2026-12-22, d08499f): 1 checkProgram/emitProgram (sonuç kaynak+ağaç+TypedProgram+tanıları birlikte sahiplenir) 2 sözdizimi hatasında da tip denetimi (bugün hiç koşmuyor, SqtDriver.cpp:57) + her token sınırında kesme testi 3 kaynak sağlayıcı kancası (ModuleLoader.cpp:53), main'siz modül 4 saqut lsp JSON-RPC 5 didOpen/Change, UTF-16 6 references listesi (kullanım aralığı -> bildirim), tanıma git, hover 7 simgeler + eklenti 8 dayanıklılık (Types.cpp static map'ler her denetimde büyür). Tanıya yapılı düzeltme + ilişkili konum. Tamamlama 2. sürüm, referans/yeniden adlandırma 3. Sorular: fix = tanıya bağlı eylem (öneri), tamamlama ilk sürümde değil (öneri), vscode-languageclient .vsix içinde (öneri).

## DAP
**Hedef (kullanıcı):** programı yavaşlatmayan kesme noktası. Bu yüzden aşağıdaki "satır başına kanca" yolu seçilmiş değildir; `int3` (süreç içinde `SIGTRAP` işleyicisi, satır ve değişken yeri LLVM'in DWARF okuyucusundan) ile karşılaştırılıp ölçülecek. Adımlama yalnız durulan thread'de bedel ödetebilir.

DAP planı (ajan raporu 2026-12-22, d08499f): süreç içi kanca + alt süreç; ön süreç DAP konuşur. Kanca yalnız `saqut dap` derlemesinde; satır başına volatile bayrak + soğuk çağrı; gölge yığın {fonksiyon, önceki, slot adresleri} thread kaydında. Durma = OS thread kancada bekler, zamanlayıcıya GEÇİLMEZ (K-103). Sayılı döngü bölme kapalı, O0. Adımlar: 0 kanca prototipi+ölçüm 1 iskelet 2 site tablosu/kesme 3 yığın+adım 4 değişken 5 pause/panic/taşma 6 thread listesi (alıcı/mutex/join bekleme nedeni alanı yok) 7 koşullu/evaluate. DECISIONS K-22 (liblldb) güncellenecek. Yığın taşmasında en eski çerçeveler eziliyor (stack.cpp:139-152): girişte pay denetimi. Sorular: thread gösterimi, hepsi dursun, taşınmış değişken <moved>, oturum yavaş olabilir, segfault'ta yereller yok.
