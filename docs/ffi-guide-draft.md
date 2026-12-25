# C kütüphanesi kullanmak (FFI kılavuzu)

**TASLAK. FFI `ffi` dalında kodlandı (dilim 1–4). §2'deki zlib örneği ve §6'daki taşıma örneği
çalıştırıldı; §6’daki SDL örneği başsız sürücüyle çalıştırıldı; §1’deki pencere örneği ve MySQL
örneği çalıştırılmadı.**

## Bugün çalışan

- Tipler: `void bool byte int uint long ulong double`, blokta `f32 i8 i16 u16 c_long c_ulong size_t`,
  `string`, `opt<string>`, `byte/int/uint/long/ulong/double` dizileri ve bunların `opt<…>` hâli,
  `handle`, `opt<Ad>`, blok içi `struct` ve `opt<…>` hâli (§5a). En çok 32 parametre. Sayılar kendiliğinden dönüşmez: `int` bir değeri `c_ulong`
  parametreye `n as ulong` diye yazın.
- `out x` sayı, `bool`, tutamaç ve blok `struct`’ı içindir; `x` **yerel değişken** olmalı ve tipi parametreninkiyle
  **birebir** aynı olmalı. Sayıda giriş-çıkıştır: C önce değişkenin değerini okur, dönüşte yazılan değer
  değişkene geçer. Tutamaçta C'ye `NULL` verilir, değişkenin eski tutamacı kapanmaz, yalnız yerine yenisi
  yazılır; sahiplik dönüşte başlar, `NULL` kuralı dönüşteki gibidir (`opt` değilse panic).
- `opt<int[]>` gibi bir parametreye `null` verilince C `NULL` görür. Boş dizi `NULL` değildir.
- Blok fonksiyonu dışarı açılamaz, değer olarak kullanılamaz, aşırı yüklenemez, doğrudan `spawn` edilemez.
  Aynı C adı bir dosyada iki blokta bildirilemez.
- C çağrısı büyük (işletim sistemi) yığınında koşar; dönene kadar o OS thread'ini tutar (§8).
- `extern` bloğu olan programda `main` sürecin ana OS thread'inde kalır (SDL bunu ister); öteki
  thread'ler sabitlenmez. `main`'in işletim sistemi thread'i yalnız ona ayrılır, bu yüzden
  `setMaxRunning(n)` sınırı `main`'in **yanındaki** thread'ler içindir.
- `saqut build` kütüphaneleri stderr'e yazar: `needs at run time: libz.so.1`; yalnız `optional` blokta
  geçenler ayrı satırda: `optional at run time: libSDL3.so.0`.
- Hata bilgisi (`errno`, `SDL_GetError`): başarısız çağrının hemen ardından, arada döngü ya da saQut
  fonksiyonu çağırmadan okuyun.
- Paylaşılan (`shared`) dizi C'ye verilemez: derleme hatası; `copy` ile kopya alın.
- Henüz yok: variadic, geri çağrı, sabit boyutlu dizi alanı, struct dizisi, struct’ı değerle geçirmek.

## 1. extern bloğu ve sarmalayıcı

`extern` bloğu, kütüphanedeki fonksiyonların saQut'taki imzalarını yazar. Gövde yazılmaz. Bellek
güvencesi bu blokta biter: yanlış yazılan imzayı derleyici yakalayamaz.

Blok ve içindekiler yalnız yazıldığı dosyada geçerlidir, `export` edilemez. Dışarıya bloğu saran bir
`export class` ya da `export` fonksiyon verilir. Tutamaç tipi dışarıya açılan bir fonksiyon ya da değer
imzasında ve `export class`'ın `public` üyesinde yazılamaz. Tek istisna `export struct` alanıdır: dışarıdaki
kod tutamacı taşır ama içini kullanamaz (§6).

```saqut
extern "libSDL3.so.0" {
    handle SDL_Window close(w) { SDL_DestroyWindow(w); }

    bool SDL_Init(flags : uint);
    opt<SDL_Window> SDL_CreateWindow(title : string, w : int, h : int, flags : ulong);
    void SDL_DestroyWindow(closes w : SDL_Window);
    string SDL_GetError();
}

const SDL_INIT_VIDEO : uint = 32;

export class Window {
    private handle_ : SDL_Window;

    Window(window : SDL_Window) {
        this.handle_ = window;
    }

    public void close() {
        SDL_DestroyWindow(this.handle_);
    }
}

export Result<Window> openWindow(title : string, width : int, height : int) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return Error("SDL_Init: " + SDL_GetError());
    }
    let created : opt<SDL_Window> = SDL_CreateWindow(title, width, height, 0 as ulong);
    let window : SDL_Window = created else {
        return Error("SDL_CreateWindow: " + SDL_GetError());
    };
    return new Window(window);
}
```

Kullanan dosya yalnız `openWindow` ve `Window`'u görür.

Blokta kullanılan sözcükler:

| Yazım | Anlamı |
|---|---|
| `handle Ad;` | içi görünmeyen tutamaç: C'nin verdiği ve yalnız C'ye geri verilen değer |
| `handle Ad close(x) { … }` | kapatıcısı olan tutamaç |
| `closes x : Ad` | bu çağrı tutamacı kapatır; sonraki kullanım panic |
| `borrowed Ad f(…)` | dönen tutamaç C'nindir: kapatıcısı koşmaz, `x.close()` ve `closes` panic verir |
| `opt<Ad>` | `NULL` olabilen tutamaç |
| `out ad : tip` | C'nin sonucu yazdığı parametre (sayı, `bool`, tutamaç) |
| `string` | `const char*`; dönen metin kopyalanır, `frees f` denirse `f` ile bırakılır |
| sayı dizisi | çağrı süresince dizinin verisinin adresi; uzunluk ayrı parametredir. C'nin yazacağı tampon `byte.create(n)` ile açılır, yazılan kadarı `slice` ile alınır |
| `struct Ad { … }`, `struct Ad(boyut) { … at ofset; }` | C yerleşimli struct (§5a) |
| `f32 i8 i16 u16 c_long c_ulong size_t` | yalnız blokta geçen C tipleri; saQut tarafında `double`, `int`, `long`, `ulong`; sığmayan değer panic |

## 2. Tam bir örnek: zlib

İki dosya, çalıştırıldı (`saqut run main.sqt` ve `saqut build`). Blok `zlib.sqt`'dedir; `main.sqt` yalnız
açılan fonksiyonları görür.

```saqut
// zlib.sqt
extern "libz.so.1", "libz.so" {
    c_ulong compressBound(sourceLen : c_ulong);
    int compress2(dest : byte[], out destLen : c_ulong, source : byte[], sourceLen : c_ulong,
                  level : int);
    int uncompress(dest : byte[], out destLen : c_ulong, source : byte[], sourceLen : c_ulong);

    handle GzFile close(file) { gzclose(file); }

    opt<GzFile> gzopen(path : string, mode : string);
    int gzwrite(file : GzFile, data : byte[], length : uint);
    int gzread(file : GzFile, data : byte[], length : uint);
    int gzclose(closes file : GzFile);
}

export Result<byte[]> pack(data : byte[]) {
    // the buffer is made by saQut, C writes into it, `slice` cuts it to what was written
    let dest : byte[] = byte.create(compressBound(data.length as ulong) as int);
    let length : ulong = dest.length as ulong;
    let code : int = compress2(dest, out length, data, data.length as ulong, 6);
    if (code != 0) {
        return Error("compress2 failed: " + (code as string), ErrorType.InvalidData);
    }
    return dest.slice(0, length as int);
}

export Result<byte[]> unpack(packed : byte[], size : int) {
    let dest : byte[] = byte.create(size);
    let length : ulong = size as ulong;
    let code : int = uncompress(dest, out length, packed, packed.length as ulong);
    if (code != 0) {
        return Error("uncompress failed: " + (code as string), ErrorType.InvalidData);
    }
    return dest.slice(0, length as int);
}

export Result<void> writeGz(path : string, data : byte[]) {
    let opened : opt<GzFile> = gzopen(path, "wb");
    let file : GzFile = opened else {
        return Error("gzopen failed: " + path, ErrorType.NotFound);
    };
    let written : int = gzwrite(file, data, data.length as uint);
    // `gzclose` writes what is buffered; the closer alone would not tell whether it worked
    let code : int = gzclose(file);
    if (written != data.length || code != 0) {
        return Error("cannot write " + path, ErrorType.Other);
    }
    return;
}

export Result<byte[]> readGz(path : string) {
    let opened : opt<GzFile> = gzopen(path, "rb");
    let file : GzFile = opened else {
        return Error("gzopen failed: " + path, ErrorType.NotFound);
    };
    let all : byte[] = [];
    let chunk : byte[] = byte.create(4096);
    while (true) {
        let read : int = gzread(file, chunk, chunk.length as uint);
        if (read <= 0) {
            file.close();
            if (read < 0) {
                return Error("damaged file: " + path, ErrorType.InvalidData);
            }
            return all;
        }
        all = all.concat(chunk.slice(0, read));
    }
    return all;
}
```

```saqut
// main.sqt
import { pack, unpack, writeGz, readGz } from "zlib.sqt";
import { encode } from "utf8";

Result<void> work() {
    let text : byte[] = encode("hello hello hello hello\n");
    let packed : byte[] = pack(text)?;
    let back : byte[] = unpack(packed, text.length)?;
    print("memory " + (back.equals(text) as string));
    writeGz("hello.gz", text)?;
    let read : byte[] = readGz("hello.gz")?;
    print("file " + (read.equals(text) as string));
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

Çıktı: `memory true`, `file true`; yazılan `hello.gz` dosyasını sistemin `gunzip`'i açar.

## 3. Kütüphane nerede aranır

1. Sistemin kütüphane yerleri (güvenlik güncellemesi alan kopya).
2. Programın klasörü ve onun `lib/` klasörü. `saqut run`'da bu kaynak dosyanın klasörüdür, derlenmiş
   programda ikilinin klasörü.
3. Derleyicinin `lib` klasörü (yalnız `saqut run`; derlenmiş programın gittiği makinede derleyici yoktur).

`/` içeren ad tam yoldur, aranmaz: `extern "/opt/foo/libfoo.so.2"`.

Bir aday ancak bloktaki **bütün** fonksiyonlar içinde varsa kabul edilir; yoksa sıradaki yere geçilir.
Hata iletisi denenen her yeri ve nedenini sayar. Aynı adlı fonksiyonun davranışı sürümler arasında
değiştiyse bu yakalanmaz: sürümü kendiniz sorun ya da tam yol yazın.

`optional`'sız blokta kütüphane ya da fonksiyon eksikse program başlamaz. `saqut check` ve editör
kütüphaneyi açmaz.

## 4. C hatasını Result'a çevirmek

C'de hata sözleşmesi yoktur: biri `false`, biri `NULL`, biri sayı döndürür. Sarmalayıcı bunu her çağrıda
denetleyip `Result`'a çevirir. Hata metni hemen, başka iş yapmadan okunur.

SDL örneği yukarıda: `false` ve `NULL`, `SDL_GetError()` metniyle `Error` olur.

MySQL:

```saqut
extern "libmysqlclient.so.21" {
    handle MYSQL close(db) { mysql_close(db); }

    opt<MYSQL> mysql_init(db : opt<MYSQL>);
    // C aynı işaretçiyi geri döndürürse aynı tutamaçtır.
    opt<MYSQL> mysql_real_connect(db : MYSQL, host : string, user : string, password : string,
                                  name : string, port : uint, socket : opt<string>, flags : c_ulong);
    int mysql_query(db : MYSQL, sql : string);
    string mysql_error(db : MYSQL);
    void mysql_close(closes db : MYSQL);
}

export class Database {
    private db : MYSQL;

    Database(db : MYSQL) {
        this.db = db;
    }

    public Result<void> run(sql : string) {
        if (mysql_query(this.db, sql) != 0) {
            return Error("mysql_query: " + mysql_error(this.db));
        }
        return;
    }

    public void close() {
        mysql_close(this.db);
    }
}

export Result<Database> connect(host : string, user : string, password : string, name : string) {
    let started : opt<MYSQL> = mysql_init(null);
    let db : MYSQL = started else {
        return Error("mysql_init: out of memory");
    };
    let connected : opt<MYSQL> = mysql_real_connect(db, host, user, password, name,
                                                    3306 as uint, null, 0 as ulong);
    if (connected == null) {
        let message : string = mysql_error(db);
        mysql_close(db);
        return Error("mysql_real_connect: " + message);
    }
    return new Database(db);
}
```

## 5. handle ve kapatıcı

Tutamaç kendi tipidir: `MYSQL` yerine `SDL_Window` verilemez, sayıya çevrilemez. Kapatıcı tutamacın
yanında saQut koduyla yazılır; C fonksiyonuna ek argüman verebilir. Kapatıcısız tutamaçta (`handle Ad;`)
`.close()` yoktur; onu yalnız `closes` işaretli C fonksiyonu bitirir.

- `x.close()` ikinci kez çağrılırsa bir şey yapmaz. Kapatılmış tutamacın başka her kullanımı ve `closes`
  işaretli bir fonksiyona verilmesi panic verir.
- C aynı açık işaretçiyi yeniden döndürürse aynı tutamaçtır. Kapatma başlayınca adres serbesttir: C onu
  yeniden verirse yeni tutamaçtır.
- Aynı işaretçi ikinci kez dönünce oluşan ikinci değer de aynı tutamaçtır: sahibi olan thread hangisini
  `move` ederse sahiplik gider. Sahibi olmayan thread'in (kopyayı alanın) `move` etmesi sahipliği taşımaz.
- `borrowed` dönen tutamaç C'nindir; runtime onun için bir şey saklamaz, ne kadar çok farklı işaretçi
  dönerse dönsün bellek büyümez (kapatıcısı ve `closes` fonksiyonu olmayan tutamaç tipi de böyledir).
  Aynı işaretçi sonradan sahipli dönerse, önceki ödünç değerle yapılan çağrılar sahipli tutamacı görür
  (`x.close()` onu kapatır). Ayrıldıkları yer: ödünç değeri `move` etmek sahipliği taşımaz; sahipli
  tutamaç kapandıktan sonra ödünç değer "kapalı" panic'i vermez (yine C'nin adresidir) ve `close()`
  "ödünç" panic'i verir. Zaten sahipli olan bir işaretçi `borrowed` dönerse aynı tutamaçtır.
- Kapatıcıyı runtime, tutamacın sahibi olan thread **panic** ile ölünce çağırır (K-162), son açılandan
  başlayarak. Thread **normal** bitince çağrılmaz: kapatmak sizin işinizdir.
- **`main` panik ederse ya da `exit` çağrılırsa kapatıcı koşmaz**, `main` normal bitince de koşmaz. Diske
  yazılması gereken bir şey varsa (örneğin sıkıştırılmış dosya) önce kendiniz kapatın.
- Bir kapatıcı beklerken (kanal, uyku) aynı gruptaki geri çağrı panik ederse o kapatma yarım kalır ve
  yeniden çalıştırılmaz: o C nesnesi kapanmadan kalır.

## 5a. C struct'ı

Blok içinde yazılan `struct`, saQut tarafında öteki struct'lar gibidir; C yerleşimi yalnız çağrı sınırında
kurulur. Alanlar C başlığındaki **sırayla** yazılır; hizalama ve boşlukları derleyici hesaplar (SysV
x86-64). saQut nesnesinin adresi C'ye hiç verilmez, C'ye her zaman bir kopya gider.

| Yazım | C'ye giden | Geri gelen |
|---|---|---|
| `f(r : Ad)` | kopyanın adresi | hiçbir şey: C'nin yazdığı atılır |
| `f(r : opt<Ad>)` | `null` ise `NULL` | hiçbir şey |
| `f(out r : Ad)` | kopyanın adresi | değişkene **yeni** bir struct yazılır |
| `f(out r : opt<Ad>)` | `null` ise `NULL` | `null` ise `null` kalır |
| `Ad f()` / `opt<Ad> f()` | | C'nin verdiği adresten kopya; bellek C'nindir |
| `Ad f() frees g` | | kopyadan sonra `g(adres)` |

- `out` eski nesneyi değiştirmez: aynı struct'ı tutan başka bir değişken eski değeri görür. `out` için
  değişkenin önceden değeri olmalıdır.
- Alan tipleri: blok tipleri (saQut'ta `f32` → `double`, `i8`/`i16`/`u16` → `int`) ve aynı dosyanın blok
  struct'ları. Sığmayan sayı çağrıda panic verir.
- `string` ve `opt<string>` alan yalnız **C'den gelen** struct'ta olur (`MYSQL_FIELD.name`); metin
  kopyalanır. Böyle bir struct'ı parametre ya da `out` yazmak derleme hatasıdır. `string` alan `NULL`
  gelirse panic.
- Blok struct'ı dosyanın dışına çıkmaz: `export` edilen imzada, `public` üyede ve `export struct` alanında
  yazılamaz.
- Union ya da büyük struct: boyutu ve her alanın yerini elle yazın, `offsetof`/`sizeof` ile başlıktan
  bakın. Yazmadığınız baytlar C'ye sıfır gider. Üst üste binen alanların hepsi okunur; C'ye giderken
  **bildirim sırasıyla** yazılır, sonraki öncekini ezer. Bir alanı değiştirip göndermek istediğinizde
  üstüne binen sonraki alanlar onu ezebilir: gönderilecek biçim için ayrı bir struct bildirmek en
  güvenlisidir. `string` alan başka bir alanın üstüne binemez.

SDL3 (başsız sürücüyle çalıştırıldı):

```saqut
extern "libSDL3.so.0" {
    struct SDL_FRect {
        x : f32;
        y : f32;
        w : f32;
        h : f32;
    }
    struct SDL_Event(128) {
        type : uint at 0;
        timestamp : ulong at 8;
        code : int at 20;
    }
    bool SDL_Init(flags : uint);
    void SDL_Quit();
    bool SDL_PushEvent(event : SDL_Event);
    bool SDL_PollEvent(out event : SDL_Event);
    bool SDL_GetRectIntersectionFloat(a : SDL_FRect, b : SDL_FRect, out result : SDL_FRect);
}

int main() {
    let a : SDL_FRect = {x = 0.0, y = 0.0, w = 10.0, h = 10.0};
    let b : SDL_FRect = {x = 4.0, y = 6.0, w = 10.0, h = 10.0};
    let both : SDL_FRect = {x = 0.0, y = 0.0, w = 0.0, h = 0.0};
    SDL_GetRectIntersectionFloat(a, b, out both);
    print((both.w as string) + " x " + (both.h as string));

    if (!SDL_Init(32 as uint)) {
        return 1;
    }
    let sent : SDL_Event = {type = 32768 as uint, timestamp = 0 as ulong, code = 42};
    SDL_PushEvent(sent);
    let got : SDL_Event = {type = 0 as uint, timestamp = 0 as ulong, code = 0};
    while (SDL_PollEvent(out got)) {
        if (got.type == 32768 as uint) {
            print(got.code as string);
        }
    }
    SDL_Quit();
    return 0;
}
```

## 5b. İşaretçiden bayt kopyalama

C bir `const char*` ya da `const void*` döndürdüğünde `string` sonuç çoğu zaman yeter. İki durumda
yetmez: veri sıfır bayt içerebiliyorsa (`string` ilk sıfırda biter) ve uzunluk ayrı bir fonksiyondan
geliyorsa. O zaman işaretçi `long` olarak alınır ve libc'nin `memcpy`'si ile bir `byte[]` içine kopyalanır.
SQLite'ta sütun okuma (`examples/ffi/sqlite.sqt` de böyle yapar):

```saqut
extern "libsqlite3.so.0" {
    handle Db close(db) { sqlite3_close_v2(db); }
    handle Stmt close(statement) { sqlite3_finalize(statement); }

    int sqlite3_open(path : string, out db : opt<Db>);
    int sqlite3_close_v2(closes db : Db);
    int sqlite3_prepare_v2(db : Db, sql : string, length : int, out statement : opt<Stmt>,
                           out tail : long);
    int sqlite3_finalize(closes statement : Stmt);
    int sqlite3_step(statement : Stmt);
    long sqlite3_column_blob(statement : Stmt, column : int);
    int sqlite3_column_bytes(statement : Stmt, column : int);
}

extern "libc.so.6" {
    long memcpy(target : byte[], source : long, length : size_t);
}

// kopya, işaretçiyi geçersiz kılacak sonraki çağrıdan önce alınır
byte[] column(statement : Stmt, index : int) {
    let pointer : long = sqlite3_column_blob(statement, index);
    let data : byte[] = byte.create(sqlite3_column_bytes(statement, index));
    if (data.length > 0 && pointer != 0) {
        memcpy(data, pointer, data.length as ulong);
    }
    return data;
}

int main() {
    let db : opt<Db> = null;
    sqlite3_open(":memory:", out db);
    let open : Db = db else {
        return 1;
    };
    let statement : opt<Stmt> = null;
    let tail : long = 0;
    sqlite3_prepare_v2(open, "select x'410042'", -1, out statement, out tail);
    let row : Stmt = statement else {
        return 1;
    };
    sqlite3_step(row);
    let data : byte[] = column(row, 0);
    print((data.length as string) + " " + (data[0] as string) + " " + (data[1] as string));
    row.close();
    open.close();
    return 0;
}
```

Çıktı: `3 65 0`.

- Sıra önemlidir: önce işaretçi, sonra uzunluk (SQLite'ın belgelediği sıra), sonra hemen kopya. Araya
  işaretçiyi geçersiz kılan bir C çağrısı koymayın.
- Hedef dizi en az `length` uzunluğunda olmalıdır; saQut bunu denetleyemez, taşan `memcpy` belleği bozar.
- Uzunluğu verilmeyen ve sıfırla biten metinde `strlen(long)` ile uzunluk alınır.

## 6. Tutamacı başka thread'e vermek

`spawn` ya da `send` ile taşınan (`move`) tutamaç alan thread'in olur; panic'te o thread'e göre kapanır.
`copy` ile verilirse sahip değişmez. `move` edilen değişkeni sonradan kullanmak derleme hatasıdır; değer
başka bir yerden de tutuluyorsa `move` çalışırken panic verir (`value is still referenced elsewhere`).

Class thread'ler arasında gitmez (K-166). Saran class tutamacı bir struct'a koyup kendi alanını `null`
yapar, struct gider, alan thread onu yeni class'a sarar. Çalıştırılan örnek:

```saqut
extern "libz.so.1" {
    handle GzFile close(file) { gzclose(file); }
    opt<GzFile> gzopen(path : string, mode : string);
    int gzclose(closes file : GzFile);
    int gzputs(file : GzFile, text : string);
}

export struct Link {
    file : GzFile;
}

export class Log {
    private file : opt<GzFile>;
    Log(link : Link) { this.file = link.file; }
    public void line(text : string) {
        let file : GzFile = this.file else {
            return;
        };
        gzputs(file, text + "\n");
    }
    public opt<Link> unwrap() {
        let file : GzFile = this.file else {
            return null;
        };
        this.file = null; // the class lets go, so that the handle can move
        let link : Link = {file = file};
        return link;
    }
    public void close() {
        let file : GzFile = this.file else {
            return;
        };
        file.close();
    }
}

void worker(link : Link, done : channel<int>) {
    let log : Log = new Log(link);
    log.line("from the thread");
    log.close();
    done.send(1);
}

export Result<opt<Link>> openLink(path : string) {
    let opened : opt<GzFile> = gzopen(path, "wb");
    let file : GzFile = opened else {
        return Error("gzopen failed: " + path);
    };
    let link : Link = {file = file};
    return link;
}

int main() {
    let opened : opt<GzFile> = gzopen("link.gz", "wb");
    let file : GzFile = opened else {
        return 1;
    };
    let first : Link = {file = file};
    let log : Log = new Log(first);
    log.line("from main");
    let link : Link = log.unwrap() else {
        return 1;
    };
    let done : channel<int> = channel<int>(1);
    spawn worker(move link, done);
    done.receive();
    return 0;
}
```

SDL penceresi gibi yalnız belli bir thread'de kullanılabilen şeylerde sorumluluk sizdedir.

## 7. İsteğe bağlı kütüphane: optional ve load()

Program kütüphane olmadan da çalışabilsin istiyorsanız:

```saqut
extern optional "libSDL3.so.0" as sdl {
    bool SDL_Init(flags : uint);
    string SDL_GetError();
}

export Result<void> startVideo() {
    sdl.load()?;
    if (!SDL_Init(32 as uint)) {
        return Error("SDL_Init: " + SDL_GetError());
    }
    return;
}
```

`main`'den önce hiçbir şey yüklenmez. `load()` eksik olanı nedeniyle söyler. Yüklemeden bloktan fonksiyon
çağırmak panic verir. Kütüphanenin yeni sürümünde gelen fonksiyonlar ayrı bir `optional` blokta durabilir;
böylece eski sürümde ana blok yine yüklenir.

## 8. Uzun süren C çağrısı

C çağrısı, onu yapan saQut thread'inin o anda üzerinde çalıştığı işletim sistemi thread'inde yapılır ve
bitene kadar onu tutar. Ötekiler durmasın diye runtime şunu yapar: tek bir çağrı 10 milisaniyeyi geçerse,
bekleyen işler için yeni bir işletim sistemi thread'i açar. Çağrı dönünce fazla olan uyur, sonra yeniden
kullanılır (K-163).

- Yalnız çağıran saQut thread'i bekler.
- `main` normal biterken süren C çağrıları beklenir. `main` panik ederse ya da `exit` çağrılırsa süreç
  hemen biter: süren çağrı yarıda kalır, C'nin `atexit` işleri çalışmaz, C'nin tamponladığı çıktı
  yazılmaz.
- Çağrıyı süre sınırıyla yapmak istiyorsanız kütüphanenin kendi ayarını kullanın; runtime C çağrısını
  yarıda kesemez.
- Ölçülen tek çağrının süresidir; art arda kısa çağrılar toplanmaz.

## 9. Nerede ne ölür

Üç sonuç: **hata** (kimse ölmez), **thread ölür** (panic, ötekiler sürer), **program ölür**. Tasarımdır,
denenmedi.

| Durum | Sonuç | Çökmemesi için |
|---|---|---|
| C fonksiyonu hatayı dönüş değeriyle söyler (`false`, `NULL`, hata kodu) | hata: sarmalayıcı `Result`'a çevirir | her dönüş değerini denetleyin; `NULL` olabilen yere `opt<…>` yazın |
| `optional` kütüphane ya da fonksiyon yok | hata: `load()` söyler | `load()` sonucunu `?` ya da `catch` ile ele alın |
| `optional`'sız kütüphane ya da fonksiyon yok | program hiç başlamaz, denenen yerler yazılır | `optional` kullanın ya da kütüphaneyi programın `lib/` klasörüne koyun |
| Yüklenmemiş `optional` bloktan çağrı | thread ölür | her yoldan önce `load()` |
| Kapatılmış tutamacı kullanma (ikinci `close()` dışında) | thread ölür | kapattıktan sonra kullanmayın |
| `borrowed` tutamacı kapatma | thread ölür | ödünç tutamacı kapatmayın; sahibi C'dir |
| `opt` olmayan yere `NULL` dönmesi (struct'ın `string` alanı dahil) | thread ölür; aynı çağrının verdiği tutamaçlar da kapatılır | `NULL` dönebilen her dönüşü `opt<…>` yazın |
| C tipine sığmayan sayı; metinde sıfır baytı | thread ölür | çağırmadan önce aralığı ve metni denetleyin |
| C çağrısı uzun sürer | kimse ölmez, yalnız o thread bekler | süre sınırını kütüphanenin ayarıyla verin |
| C'nin içinde çökme: geçersiz adres, `abort()`, iki kez bırakma | program ölür, yakalanamaz | tutamacı tek yerden kapatın; güvenmediğiniz kütüphaneyi ayrı süreçte çalıştırın (§10) |
| İmza yanlış (eksik parametre, yanlış tip) | program ölür ya da sessizce yanlış sonuç | imzayı başlık dosyasından bakın; sarmalayıcıyı küçük girdiyle deneyin |
| C, büyük yığını da taşırır (sonsuz özyineleme) | program ölür | girdiyi sınırlayın |

"Thread ölür" satırları `main`'de olursa **program** ölür. Thread ölünce sahip olduğu tutamaçların
kapatıcıları çalışır. `lock` içinde ölürse mutex zehirlenir ve sonraki her `lock` panic verir.

C'nin içindeki çökme yakalanmaz, çünkü kütüphane programla aynı belleği kullanır: hangi bölümü bozduğu
bilinemez.

## 10. Güvenmediğiniz kütüphane: ayrı süreç

Kütüphaneyi kullanan küçük bir program yazın (`helper.sqt`, derlenmiş adı `helper`) ve ana programdan
çalıştırın. O çökerse yalnız o ölür. `process` modülü bugün de çalışır.

```saqut
import { exec, ExecResult } from "process";

Result<string> convert(path : string) {
    let done : ExecResult = exec("./helper", [path])?;
    if (done.code != 0) {
        return Error("helper failed with code " + (done.code as string));
    }
    return done.output as string;
}
```

Uzun yaşayan yardımcı için `startProcess` kullanılır; girdi ve çıktı borudan akar.

## 11. Bu sürümde olmayanlar

Geri çağrı (C'nin saQut fonksiyonunu çağırması), C'nin sakladığı tampon ya da struct (`z_stream`),
sabit boyutlu dizi alanı, struct dizisi, struct'ı değerle geçirmek
(aşama 2); başlıktan üretici (aşama 3). Başka işletim sistemi thread'inden gelen geri çağrı, `va_list`,
Windows: yok.
