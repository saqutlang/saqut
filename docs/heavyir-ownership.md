# HeavyIR sahiplik (RC) sözleşmesi

Tek doğruluk kaynağı bu dosyadır. `docs/heavyir-lowering.md` indirgemeyi, bu dosya **kimin neyi
sahiplendiğini** anlatır. HeavyIR'da retain/release her zaman açık komuttur; backend hiçbirini
kendiliğinden eklemez, silmez ya da sıralamaz. Sayaç tutarlılığı tamamen frontend'in sorumluluğundadır.

## Kavramlar

- **Sahipli (+1):** değeri tutan taraf bir sayaç payına sahiptir ve onu ya bir yere **taşımak** (move)
  ya da `release` etmek zorundadır. Aksi halde sızıntı olur.
- **Ödünç (borrow):** sayaç payı yoktur. Değer, sahibi yaşadığı sürece geçerlidir. Sahibi onu
  bırakırsa ya da üzerine yazarsa ödünç referans **sarkar** (use-after-free). Ödünç değeri sahibinden
  uzun yaşatmanın tek yolu `retain`'dir.
- **Taşıma (move):** operandın sayaç payı hedefe geçer; sayaç değişmez. Taşıyan komuttan sonra
  kaynak değer sahipli sayılmaz.
- Sadece `isRef()` (obj, string, array), `opt<ref>` ve referans içeren `struct` tipleri sayaç taşır.
  Sayısal/bool operandlar bu tablonun dışındadır (sütunda "—").
- `string_const` literalleri ve `-1` sayaçlı nesneler ölümsüzdür; retain/release onlara yazmaz.
- `$değişken`e yazan komut (`$x = …`) sonucu **sayaç değiştirmeden** saklar; eski değeri bırakmaz.
  Eski değeri bırakmak frontend'in işidir.

## a) Komut tablosu

Sütunlar: *operandlar* (borrow = ödünç okunur, move = sahiplik hedefe geçer, consume = sayaç payı
tüketilir) ve *sonuç* (+1 sahipli, ödünç, değer = RC'siz).

| Komut | Operandlar | Sonuç | Not |
|---|---|---|---|
| `add` | — | değer | sayısal |
| `sub` | — | değer | sayısal |
| `mul` | — | değer | sayısal |
| `div` | — | değer | sayısal |
| `rem` | — | değer | sayısal |
| `neg` | — | değer | sayısal |
| `add_wrap` | — | değer | sayısal |
| `sub_wrap` | — | değer | sayısal |
| `mul_wrap` | — | değer | sayısal |
| `and` | — | değer | sayısal/bool |
| `or` | — | değer | sayısal/bool |
| `xor` | — | değer | sayısal/bool |
| `not` | — | değer | sayısal/bool |
| `shl` | — | değer | sayısal |
| `shr` | — | değer | sayısal |
| `eq` | borrow | değer (bool) | obj/array/opt için işaretçi eşitliği; sayaç değişmez |
| `ne` | borrow | değer (bool) | `eq` gibi |
| `lt` | — | değer (bool) | sayısal |
| `le` | — | değer (bool) | sayısal |
| `gt` | — | değer (bool) | sayısal |
| `ge` | — | değer (bool) | sayısal |
| `conv` | — | değer | sayısal dönüşüm |
| `conv_wrap` | — | değer | kontrolsüz tamsayı dönüşümü |
| `copy` | borrow | **ödünç** (kaynağın takma adı) | asla retain etmez; sonuç `$değişken`e yazılır. Struct kopyasına sahiplik gerekiyorsa ayrıca `retain Struct %s` |
| `select` | borrow, borrow | **ödünç** (seçilen operand) | sayaç değişmez |
| `struct_new` | alanlar: **move** | değer (struct); ref alanlarının payını taşır | sonuç `$değişken`e/`%geçici`ye gider; struct'ı bırakmak `release Struct` |
| `obj_new` | alanlar: **move** | **+1** | `rt_new` rc = 1 verir |
| `field_get` | taban: borrow | **ödünç** (alanın sahibi taban) | ref alanda sahiplik alınmaz; saklanacaksa `retain` |
| `field_set` | taban: borrow, değer: **move** | — | **eski değer bırakılmaz**; önce `field_get` ile oku, yaz, sonra `release` |
| `global_load` | — | **ödünç** (değerin sahibi global) | `field_get` gibi; saklanacaksa `retain`. Başlangıç değeri sıfırdır: ref tipli globalin başlatılmadan okunmaması frontend'in garantisidir (K-72) |
| `global_store` | değer: **move** | — | **eski değer bırakılmaz** (`field_set` gibi): önce `global_load` ile oku, yaz, sonra `release`. Program sonunda ref tipli globalleri bırakmak frontend'in işi |
| `string_const` | — | ödünç (ölümsüz) | `$değişken` başlangıcında literal olarak da yazılabilir |
| `string_len` | borrow | değer | sayaç değişmez |
| `bytes_find` | kaynak: borrow | değer (i64) | `bytes_find %src, %byte, %from`: `from`dan itibaren ilk `byte`ın ofseti, yoksa -1 (`from` veri dışındaysa da -1); string ya da `array<u8>` üzerinde, tek `memchr` |
| `string_letters` | borrow | değer | başlıkta saklı harf (kod noktası) sayısı; henüz bilinmiyorsa -1. Literal ve bilinen iki string'in birleşimi sayıyı taşır; kalanını std `letterCount` bir kez yazar |
| `string_set_letters` | borrow | — | harf sayısını başlığa yazar (yalnız std `letterCount`; string içeriği değişmez, sayı içerikten türetilen önbellektir) |
| `string_concat` | borrow, borrow | **+1** | yeni string |
| `string_eq` | borrow, borrow | değer (bool) | içerik karşılaştırması |
| `string_get` | borrow | değer (u8) | sınır kontrollü |
| `string_get_unchecked` | borrow | değer (u8) | `string_get` ile aynı, sınır kontrolü YOK; indeksin sınır içinde olduğunu frontend garanti eder (for-each) |
| `array_new` | — | **+1** | boş dizi, kapasite verilir |
| `array_new_zero` | uzunluk: — | **+1** | len = cap = n, tüm baytlar sıfır; sadece sıfırın geçerli olduğu eleman tiplerinde (sayı/bool, ilkel alanlı struct, `opt<T>`). Eleman değeri `opt<T>` ise null'dır, sahip yoktur |
| `array_new_uninit` | uzunluk: — | **+1** | len = cap = n, elemanlar SIFIRLANMAZ (`malloc`); yalnız referans içermeyen eleman tipi. **Doğrulayıcı kuralı:** sonuç yalnız oluşturulduğu blokta kullanılır ve ilk kullanımı `bytes_copy %sonuç, 0, kaynak, ofset, n` olmalıdır (hedef ofseti sabit 0); `n`, ayırmadaki uzunluk değeriyle AYNI değerdir (tam kopya). Böylece çöp bayt hiçbir komut tarafından okunamaz, bırakılamaz, saklanamaz. Döngüyle doldurma bu komutla yapılamaz (`array_new_zero` kalır). Yalnız dilin içinden üretilen `as byte[]` kullanır; dil düzeyindeki diziler sıfırlı kalır |
| `string_new_uninit` | — | **+1** | `string_new` gibi, ama `n` gövde baytı sıfırlanmaz (kuyruk yine sıfır); `array_new_uninit` ile AYNI ilk-kullanım kuralı |
| `array_pop` | dizi: borrow | — | son elemanı bırakır (release; ref içermeyen tipte yalnız `len--`) ve boyu 1 kısaltır; boş dizide sınır paniği. Elemanı geri vermez: çağıran önce `array_get` ile kopyasını (retain) alır. Yalnız std'nin `pop`/`removeAt`/`clear` üyeleri için |
| `array_push_reserved` | dizi: borrow, değer: **move** | — | `array_push` gibi, ama kapasite kontrolü YOK: çağıran önce `array_reserve` ile yer açmış olmalıdır (aşarsa bellek bozulur). Boyunu bilen std üyeleri için (`map`, `slice`, `concat`): döngüde büyütme dalı olmaz, LLVM `len`/`data` yüklemelerini döngü dışına çıkarabilir |
| `array_fill` | dizi: borrow, değer: **move** | — | `array_fill T %a, %i, %v`: `i` numaralı yuvaya (uzunluğun ötesinde, `array_reserve` ile açılmış) değeri taşır; eski içerik bırakılmaz (çöp), sınır kontrolü YOK, başlığa YAZMAZ. Doldurma kuralı: dizi `array_new` (len 0) + `array_reserve n` ile başlar; len 0 kaldığı sürece doldurulan yuvalar dizinin parçası SAYILMAZ, bu yüzden yarım dolu dizi okunamaz, kaçamaz, bırakılırken eleman bırakılmaz (çift bırakma yok; panic süreci sonlandırır, kısmi yuvalar yalnız sızar); `array_set_len` hepsini tek yazmayla sayar |
| `array_set_len` | dizi: borrow | — | `array_set_len T %a, %n`: uzunluğu `n` yapar; `[0, n)` yuvalarının hepsi `array_fill` ile yazılmış ve `n <= kapasite` olmalıdır (çağıranın sorumluluğu, doğrulanmaz). Doldurma döngüsünden sonra BİR kez |
| `array_reserve` | dizi: borrow | — | kapasiteyi en az `n` yapar (veri bloğu taşınabilir; uzunluk değişmez); sonucun boyunu bilen std üyeleri (`map`, `slice`, `concat`) için |
| `array_len` | borrow | değer | |
| `array_get` | dizi: borrow | **ödünç** (elemanın sahibi dizi) | ref elemanda sahiplik alınmaz |
| `string_new` | — | **+1** | `n` sıfır baytlık yeni string (+ 4 baytlık sıfır kuyruk); `rt_new` rc = 1 verir. `$değişken` başlangıcında kullanılabilir |
| `bytes_copy` | hedef, kaynak: borrow | — | `bytes_copy %dst, %dstFrom, %src, %srcFrom, %n`: `n` baytı kaynaktan (`srcFrom` ofsetinden) hedefin `dstFrom` ofsetine kopyalar; her iki taraf string ya da `array<u8>`; sınır kontrolü YOK, aralıklar çakışmaz. Hedef string yalnız `string_new`in az önce ürettiği olabilir |
| `string_set_unchecked` | string: borrow | — | yalnız `string_new`in az önce ürettiği, henüz paylaşılmamış string'e bayt yazar; sınır kontrolü YOK. String'ler paylaşıldıktan sonra değişmez kalır; bu kuralı frontend korur |
| `array_set_unchecked` | dizi: borrow, değer: — | — | `array_set` gibi, sınır kontrolü YOK ve eski değer bırakılmaz: yalnız sayı/bool eleman (RC'siz) için; indeksi frontend garanti eder |
| `array_get_unchecked` | dizi: borrow | **ödünç** | `array_get` ile aynı, sınır kontrolü YOK; indeksi frontend garanti eder (for-each) |
| `array_set` | dizi: borrow, değer: **move** | — | **eski eleman bırakılmaz** (`field_set` gibi) |
| `array_push` | dizi: borrow, değer: **move** | — | dizi büyüyebilir; dizi referansı sabit kalır, ama daha önce alınmış eleman ödünçleri geçersiz olabilir |
| `opt_none` | — | değer (null; sahip yok) | |
| `opt_some` | değer: **move** | opt'a taşınmış pay (**aynı pointer**) | sayaç değişmez |
| `opt_is` | borrow | değer (bool) | |
| `opt_unwrap` | borrow | **ödünç** (aynı pointer) | boşsa panic |
| `retain` | borrow (sayaç +1) | — | etkisiz tipte (`hasRefs` yok) verifier hatası |
| `init` | hedef `$x`: yazılır (uninit olmalı); değer: **move** | — | `var T $x = uninit` değişkenin ilk ataması. Eski değer yoktur, hiçbir şey release edilmez. Kesin atama analizi: yalnızca KESİN-BAŞLATILMAMIŞ durumda geçerli |
| `release` | **consume** (sayaç −1) | — | 0'a inerse nesne ve içindeki ref'ler bırakılır; sonrasında operand kullanılamaz |
| `fn_ref` | — | değer (fonksiyon adresi) | |
| `call` | argümanlar: **borrow** (parametreler ödünç); `owned` parametre konumundaki argüman **move** (bir +1 tüketilir, bkz. §d) | ref döndürüyorsa **+1** | çağrılan kendi saklayacağını `retain` eder; `owned` parametre için çağıran +1'i verir, çağrıdan sonra o argümanı bırakmaz |
| `call_indirect` | fonksiyon: borrow, argümanlar: **borrow** | ref döndürüyorsa **+1** | `call` gibi |
| `var_ref` | `$x`: borrow (adresi alınır) | değer (`stackref<T>`, RC'siz) | `$x`'in sayacı değişmez; referans `$x`'e ait değeri sahiplenmez |
| `ref_load` | referans: borrow | **ödünç** (değerin sahibi hedef `$değişken`) | `field_get` gibi; saklanacaksa `retain` |
| `ref_store` | referans: borrow, değer: **move** | — | **eski değer bırakılmaz** (`field_set` gibi): önce `ref_load` ile oku, yaz, sonra `release` |
| `bind` | fonksiyon: —, ortam: **kopya** (çerçeve yuvasına yazılır) | değer (`bound`, RC'siz) | ortam RC'li alan taşımamalı; frontend'in ortamı yalnız `stackref`/`bound` alanlı struct'tır. Taşırsa sayaç değişmez, sahibi frontend'dir |
| `call_bound` | bound: borrow, argümanlar: **borrow** | ref döndürüyorsa **+1** | `call` gibi |
| `obj_view` | borrow | **ödünç** (aynı nesne, önek tipiyle görünür) | sayaç değişmez; `copy` gibi |
| `anyobj_from` | borrow | **ödünç** (aynı nesne, `anyobj<T>` tipiyle) | sayaç değişmez; saklanacaksa `retain anyobj<T>` |
| `ref_bits` | borrow | değer (`i64`) | referansın işaretçisi sayı olarak; sayaç değişmez. Sayıyı saklayan, sayaç payını (önce `retain`) kendi sayar: sayıdan geri dönen referansı bırakan `release` eder |
| `bits_ref` | `i64`: değer | **ödünç** (verilen tipte referans) | sayı `ref_bits`'ten gelmiş ve nesne yaşıyor olmalı (frontend'in sorumluluğu); sayaç değişmez |
| `weak_new` | x: borrow | **+1** (zayıf kutu, tip `weak.T`) | hedefin sayacı değişmez, yalnız `RC_HAS_WEAK` biti konur; aynı hedef için aynı kutu döner (kutunun sayacı +1). Kutu sayılmayan bir hedef işaretçisi taşır; döngü analizinde kenar vermez |
| `weak_get` | w: borrow | **+1** (`opt<T>`) | hedef yaşıyorsa retain edilmiş hedef, ölmüşse `null`; ölümü `rt_release_dead` ve döngü toplayıcı kutuya yazar |
| `call_runtime` | argümanlar: borrow | referans dönüşü **+1** (owned); diğer dönüşler Plain | `call_runtime T @rt_ad(args)`: kayıtlı runtime sembolü (`runtimeSignature` tablosu) çağrısı; bilinmeyen ad ya da imza uyuşmazlığı doğrulayıcı hatasıdır. Hata kanalı yok, runtime yalnız panic verebilir (K-35) |
| `safepoint` | — | — | sayaç/sahiplik değişmez; olası bir thread geçişi: rc-opt için engeldir (iki yanındaki retain/release çifti silinmez). Doğrulayıcı: yalnız giriş bloğunun başında ya da geri dönüş kenarı dalından hemen önce (K-103) |
| `call_table` | alıcı: borrow, argümanlar: **borrow** | ref döndürüyorsa **+1** | `call` gibi; fonksiyon alıcının kendi desc'indeki tablodan okunur |
| `ret` | değer: **move** (ref ise çağırana +1 gider) | — | fonksiyon bitmeden sahipli yereller bırakılmış olmalı |
| `br` | — | — | |
| `condbr` | — | — | |
| `unreachable` | — | — | |

Bu tablodaki her komutun satırı bulunmak zorundadır: `saqut-tests` HeavyIR komut enum'undaki her
komutun adını `| \`ad\` |` biçiminde bu tabloda arar; eksik satır testi başarısız kılar.

Optimizasyon: `rc-opt` geçişi bu sözleşmeye dayanır (retain/release çiftlerini yalnızca bu tablodaki "sayaç değişmez/yazma yok"
komutları arasında eler; ayrıntı: `heavyir-lowering.md` "rc-opt"). Tabloya yeni bir komut eklenirse ve rc-opt'un güvenli aralık
listesinde değilse, geçiş onu engelleyici sayar (güvenli yön).

## b) Frontend'in sorumlulukları (12 RC kuralı)

Bu kuralları tek tek bozan mutasyon taraması geçici frontend'le birlikte silindi; kalıcı frontend'in kabul şartı 12 mutasyonun
hepsinin yakalanmasıdır (DECISIONS.md K-59). "Yakalayan" sütunu silinmeden önceki son taramanın sonucudur (kayıt: issue #307 raporu).
Üç yakalama kanalı vardır: **sızıntı sayacı** (eksik release), **çökme/yanlış çıktı** (eksik retain)
ve **ASan** (sessiz use-after-free). Sızıntı sayacı use-after-free'yi tek başına yakalamaz.

| # | Kural | Gerekçe | İhlalde | Yakalayan |
|---|---|---|---|---|
| 1 | Alan/eleman/parametre kaynaklı **ödünç argüman, çağrı süresince retain edilir**, çağrıdan sonra release | çağrılan, argümanın sahibi olan alanı üzerine yazabilir | **use-after-free** (yanlış çıktı) | MUT 1: `rc_strings` (`n5` yerine `7`); ASan raporu |
| 2 | Bir operandın sonrasındaki operandlarda **çağrı varsa** önceki ödünç referans retain edilir | sonraki çağrı ilk operandın sahibini değiştirebilir | **use-after-free** (çökme 139) | MUT 2: `rc_flow` (139, çıktı yok); ASan |
| 3 | **Sahipli geçici taban**, ondan okunan değer alındıktan sonra bırakılır | taban +1'dir, kimse release etmezse kalır | **sızıntı** | MUT 3: `rc_flow` 6, `rc_more` 9 canlı ayırma |
| 4 | `field_set`/`array_set` **eski değeri bırakır** (oku → yaz → release) | sözleşme eski değeri bırakmaz | **sızıntı** | MUT 4: `sort` 4005, `rc_strings` 2, `rc_flow` 3, `rc_more` 3 |
| 5 | Çağrı sonrası **sahipli argüman geçicileri** bırakılır | çağrı argümanı ödünç alır, sahibi çağırandır | **sızıntı** | MUT 5: 6 program |
| 6 | **Ödünç değer saklanmadan önce retain edilir** (yerel/alan/eleman/opt'a yazma) | saklanan her referans kendi payına sahip olmalı | **use-after-free / çift release** (çökme, abort, sonsuz döngü) | MUT 6: 12 test; ASan |
| 7 | **Kapsam sonunda** o kapsamın yerelleri bırakılır | yerel sahibi kapsamdır | **sızıntı** | MUT 7: `list` 1 000 001, `sort` 4009 … 6 program |
| 8 | `break`/`continue` **döngü gövdesindeki yerelleri** bırakır | akış kapsam sonuna uğramaz | **sızıntı** | MUT 8: `rc_flow` 11, `rc_strings` 3 |
| 9 | `return` **ödünç değeri retain ederek** döner | dönüş değeri çağırana +1 gider | **use-after-free** (çökme/abort) | MUT 9: 10 test |
| 10 | **Sahipli geçici tabandan okunan referans** taban bırakılmadan önce retain edilir | taban ölünce alan değeri de ölür | **use-after-free** (abort + yanlış çıktı) | MUT 10: `rc_flow`; ASan |
| 11 | **Yerel atamada eski değer bırakılır** (yeniyi sahiplen → eskiyi release → yaz) | `$x = …` eski değeri bırakmaz | **sızıntı** | MUT 11: `list` 1 000 000, `rc_strings` 6 … 4 program |
| 12 | `return` o ana kadar **bildirilmiş tüm yerelleri** bırakır | dönüş akışı kapsam sonlarına uğramaz | **sızıntı** | MUT 12: `calc` 75, `list` 1 000 000 … 5 program |

Tasarım notları (kural değil, ama aynı sözleşmeden):
- Atama sırası "yeni sahiplen → eskiyi bırak → yaz"dır; `x = x.next` ve `a = a` bu sırayla doğru çalışır.
- `&&`/`||` bloğu böler; `%geçici` blok-yereldir. Sahipli bir geçici, bölmeden önce `$`
  değişkene aktarılır (spill), yoksa sızar ya da doğrulayıcı hatası verir.
- Sahipli bir değer, kendisinden sonraki bir operand hesaplanırken bekliyorsa ve o operand erken çıkabiliyorsa
  (`?`, ya da içindeki bir blokta `return`/`break`/`continue`/`yield`; lambda gövdesi sayılmaz), değer o sürece
  en içteki kapsamın yerelleri gibi listelenir: her çıkış yolu onu bırakır, operand bitince listeden alınır ve
  sahiplik tüketene döner (`emit/PendingValues`). Ödünç değerler bu kurala girmez.
- Operandlar soldan sağa okunur: sonraki bir operanddaki blok atama (ya da `send`/`spawn`) yapıyorsa, önceki
  değişken okuması o anda kopyalanır ve ödünç referans retain edilir (`keepAsRead`); eski değer kullanılana kadar yaşar.
  `x op= blok` de, blok hedefi atıyorsa, `x = x op blok` gibi eski hedefi önce okur; çağrılı sağ taraf hedefi
  en son okur. `spawn`'a taşınan bir yerel, aynı argüman listesinde sonradan atanamaz (derleme hatası).

## d) Sahipli parametreler (`owned`, DECISIONS.md K-111)

Varsayılan parametre ödünçtür (§a). Bir parametre `owned` işaretliyse (`func … @X.init(owned opt<T> %p)`) sözleşme tersine döner:

- **Çağrılan taraf:** parametre girişte +1 sahiplidir. Her yolda ya bir yere **taşınır** (`field_set`, `array_push`, `obj_new`/`struct_new`
  alanı, `init`, `ret`, başka bir `owned` konum …) ya da `release` edilir. Aksi halde sızıntı olur. Parametre `%` değeridir:
  `$x = copy %p` onu bir yerele taşır (sayaç değişmez), yerelin kapsam sonu release'i artık parametrenin payını bırakır.
- **Çağıran taraf:** `owned` konuma verilen argüman bir +1 tüketir. Argüman sonradan kullanılmayan +1 bir geçiciyse (`call`/`obj_new` sonucu,
  `opt_some` ile sarılmış +1) doğrudan verilir ve çağrıdan sonra **bırakılmaz**. Aksi halde (yerel, alan, ödünç) çağrıdan önce
  `retain` edilir ve o +1 verilir.
- **Doğrulayıcı:** `owned` yalnızca `hasRefs()` tipinde ve gövdeli (extern olmayan) fonksiyonda geçerlidir; `fn_ref`/`bind` ile
  alınan, tablo yuvası olan ya da `call_indirect`/`call_bound`/`call_table` ile çağrılan fonksiyonun `owned` parametresi olamaz
  (dolaylı çağrı ödünç verir): doğrulayıcı hata verir. Parametrenin sahipliği tipin parçası değildir.
- **rc-opt:** `owned` konum, kural C için taşıyan kullanımdır.
- Frontend yalnız kurucu `init` fonksiyonlarında kullanır (DECISIONS.md K-111).

## c) Kaldırılan kural: "release sonrası slotu null'la"

İlk frontend sürümü her `release`'in ardından referans slotunu `null`'a yazıyordu ("bayat slot ikinci
kez bırakılmasın"). **Gereksiz çıktı ve kaldırıldı**, çünkü:

1. Erken çıkışlar (`return`/`break`/`continue`) yalnızca **o noktaya kadar bildirilmiş** yerelleri bırakır.
2. Her bildirim slotu yeniden başlatır; henüz bildirilmemiş yerel hiç bırakılmaz.
3. Kapsam sonunda bırakılan yerel, kapsam kapandığı için bir daha okunamaz; slot havuzdan yeniden
   alındığında bildirimle yeniden yazılır.

Yani bayat bir slotu ikinci kez bırakacak bir yol yoktur. Kaldırmanın kanıtı: bu kuralı bozan mutasyon
(eski MUT 3) hiçbir testte fark edilmedi. Her release'ten sonraki fazladan `store` ortadan kalktı ve
MUT 3 yerine "sahipli taban bırakılmaz" kuralı (yukarıda #3) geldi.
