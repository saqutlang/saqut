# C kütüphanesi kullanmak (FFI kılavuzu)

**TASLAK. FFI'nin 1. dilimi `ffi` dalında kodlandı (aşağıda "Dilim 1'de çalışan"); kalan bölümlerdeki
örnekler tasarımdır, çalıştırılmadı.**

## Dilim 1'de çalışan

```saqut
extern "libz.so.1", "libz.so" {        // adlar sırayla denenir
    c_ulong compressBound(sourceLen : c_ulong);
    int compress2(dest : byte[], out destLen : c_ulong, source : byte[], sourceLen : c_ulong,
                  level : int);
}

// çağrıda da `out` yazılır; değişken önce C'ye gider, dönüşte yazılır
let status : int = compress2(dest, out length, source, size, 6);
```

- Tipler: `void bool byte int uint long ulong double`, blokta `f32 i8 i16 u16 c_long c_ulong size_t`,
  `string`, `opt<string>`, `byte/int/uint/long/ulong/double` dizileri. `out` yalnız sayı ve `bool`.
  En çok 32 parametre.
- Blok fonksiyonu dışarı açılamaz, değer olarak kullanılamaz, aşırı yüklenemez, doğrudan `spawn` edilemez.
- C çağrısı büyük (işletim sistemi) yığınında koşar; dönene kadar o OS thread'ini tutar.
- `saqut build` çalışma anında gereken kütüphaneleri stderr'e yazar: `needs at run time: libz.so.1`.
## Dilim 2'de eklenen

- `handle Ad;`, `handle Ad close(x) { … }`, `closes`, `opt<Ad>`, `x.close()`; aynı işaretçi ikinci kez
  dönerse aynı tutamaçtır. Kapatıcı yalnız sahibi panic ile ölünce kendiliğinden koşar.
- `extern optional "…" as ad { … }` ve `ad.load()`; ilk sonuç saklanır (ikinci çağrı aynısını verir).
- `frees f`: `f` aynı kütüphanenin `void f(char *)` fonksiyonudur, ayrıca bildirilmez.
- 10 ms'yi geçen C çağrısına yedek işçi (§7). `preempt` kapalıyken de çalışır.
- Paylaşılan (`shared`) dizi C'ye verilemez: derleme hatası; `copy` ile kopya alın.
- Hata bilgisi (`errno`, `SDL_GetError`): başarısız çağrının hemen ardından, arada döngü ya da saQut
  fonksiyonu çağırmadan okuyun.
- Henüz yok (derleyici "bu sürümde yok" der): `borrowed`, blok içi `struct`, variadic. Geri çağrı da yok.
  `out` ile tutamaç alınamaz.

## 1. extern bloğu ve sarmalayıcı

`extern` bloğu, kütüphanedeki fonksiyonların saQut'taki imzalarını yazar. Gövde yazılmaz. Bellek
güvencesi bu blokta biter: yanlış yazılan imzayı derleyici yakalayamaz.

Blok ve içindekiler yalnız yazıldığı dosyada geçerlidir, `export` edilemez. Dışarıya bloğu saran bir
`export class` ya da `export` fonksiyon verilir. Tutamaç tipi dışarıya açılan bir imzada ya da `public`
alanda yazılamaz.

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
| `opt<Ad>` | `NULL` olabilen tutamaç |
| `out ad : tip` | C'nin sonucu yazdığı parametre |
| `string` | `const char*`; dönen metin kopyalanır, `frees f` denirse `f` ile bırakılır |
| sayı dizisi | çağrı süresince dizinin verisinin adresi |
| blok içi `struct` | C yerleşimli, işaretçiyle geçer; union: `struct SDL_Event(128) { kind : uint at 0; key : uint at 24; }` |
| `f32 i8 i16 u16 c_long c_ulong size_t` | yalnız blokta geçen C tipleri; saQut tarafında `double`, `int`, `long`, `ulong`; sığmayan değer panic |

## 2. Kütüphane nerede aranır

1. Sistemin kütüphane yerleri (güvenlik güncellemesi alan kopya).
2. Programın klasörü ve onun `lib/` klasörü.
3. Derleyicinin `lib` klasörü (yalnız `saqut run`; derlenmiş programın gittiği makinede derleyici yoktur).

`/` içeren ad tam yoldur, aranmaz: `extern "/opt/foo/libfoo.so.2"`.

Bir aday ancak bloktaki **bütün** fonksiyonlar içinde varsa kabul edilir; yoksa sıradaki yere geçilir.
Hata iletisi denenen her yeri ve nedenini sayar. Aynı adlı fonksiyonun davranışı sürümler arasında
değiştiyse bu yakalanmaz: sürümü kendiniz sorun ya da tam yol yazın.

`optional`'sız blokta kütüphane ya da fonksiyon eksikse program başlamaz. `saqut check` ve editör
kütüphaneyi açmaz.

## 3. C hatasını Result'a çevirmek

C'de hata sözleşmesi yoktur: biri `false`, biri `NULL`, biri sayı döndürür. Sarmalayıcı bunu her çağrıda
denetleyip `Result`'a çevirir. Hata metni hemen, başka iş yapmadan okunur.

SDL örneği yukarıda: `false` ve `NULL`, `SDL_GetError()` metniyle `Error` olur.

MySQL:

```saqut
extern "libmysqlclient.so.21" {
    handle MYSQL close(db) { mysql_close(db); }

    opt<MYSQL> mysql_init(db : opt<MYSQL>);
    // BELİRSİZ: C aynı işaretçiyi geri döndürür (ikinci bir tutamaç mı olur?).
    // BELİRSİZ: socket için NULL gerekir; opt<string> parametre planda yazılı değil.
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
                                                    3306 as uint, null, 0 as long);
    if (connected == null) {
        let message : string = mysql_error(db);
        mysql_close(db);
        return Error("mysql_real_connect: " + message);
    }
    return new Database(db);
}
```

## 4. handle ve kapatıcı

Tutamaç kendi tipidir: `MYSQL` yerine `SDL_Window` verilemez, sayıya çevrilemez. Kapatıcı tutamacın
yanında saQut koduyla yazılır; C fonksiyonuna ek argüman verebilir.

Kapatıcıyı runtime, tutamacın sahibi olan thread **panic** ile ölünce çağırır (K-162), son açılandan
başlayarak. Thread **normal** bitince çağrılmaz: kapatmak sizin işinizdir. `main` biterse program biter,
kapatıcı koşmaz; diske yazılması gereken bir şey varsa (örneğin sıkıştırılmış dosya) önce kendiniz
kapatın.

## 5. Tutamacı başka thread'e vermek

`spawn` ya da `send` ile taşınan (move) tutamaç alan thread'in olur; panic'te o thread'e göre kapanır.
`copy` ile verilirse sahip değişmez.

```saqut
// Same file as the extern block.
void worker(db : MYSQL) {
    if (mysql_query(db, "delete from sessions") != 0) {
        print(mysql_error(db));
    }
    db.close();
}

void start(db : MYSQL) {
    spawn worker(db);
}
```

Class thread'ler arasında gitmez (K-166). Başka dosyadaki kod da bağlantıyı verebilsin diye saran class
paketleyip açar: tutamacı taşıyan bir struct çıkarır, struct gider, alan thread onu yeni class'a sarar.

```saqut
// database.sqt, extern bloğunun dosyası
export struct Link {
    db : MYSQL; // dışarıdaki kod taşır, içini kullanamaz
}

export class Database {
    private db : MYSQL;
    Database(link : Link) { this.db = link.db; }
    public Link unwrap() { return {db = this.db}; }
}
```

```saqut
// main.sqt
void worker(link : Link) {
    let database : Database = new Database(link); // açar, yeniden sarar
}

spawn worker(database.unwrap());                  // paketler, sahiplik alana geçer
```

Bugün `move` tutamacın başka yerden tutulmamasını ister: veren class kendi alanını (`opt<MYSQL>`)
önce `null` yapar. Verdikten sonra eski `Database` kullanılmaz: tutamaç artık onun değildir, kullanım panic olur.

SDL penceresi gibi yalnız belli bir thread'de kullanılabilen şeylerde sorumluluk sizdedir.

## 6. İsteğe bağlı kütüphane: optional ve load()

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

## 7. Uzun süren C çağrısı

C çağrısı, onu yapan saQut thread'inin o anda üzerinde çalıştığı işletim sistemi thread'inde yapılır ve
bitene kadar onu tutar. Ötekiler durmasın diye runtime şunu yapar: tek bir çağrı 10 milisaniyeyi geçerse,
bekleyen işler için yeni bir işletim sistemi thread'i açar. Çağrı dönünce fazla olan uyur, sonra yeniden
kullanılır (K-163).

- Yalnız çağıran saQut thread'i bekler.
- Çağrıyı süre sınırıyla yapmak istiyorsanız kütüphanenin kendi ayarını kullanın; runtime C çağrısını
  yarıda kesemez.
- Ölçülen tek çağrının süresidir; art arda kısa çağrılar toplanmaz.

## 8. Nerede ne ölür

Üç sonuç: **hata** (kimse ölmez), **thread ölür** (panic, ötekiler sürer), **program ölür**. Tasarımdır,
denenmedi.

| Durum | Sonuç | Çökmemesi için |
|---|---|---|
| C fonksiyonu hatayı dönüş değeriyle söyler (`false`, `NULL`, hata kodu) | hata: sarmalayıcı `Result`'a çevirir | her dönüş değerini denetleyin; `NULL` olabilen yere `opt<…>` yazın |
| `optional` kütüphane ya da fonksiyon yok | hata: `load()` söyler | `load()` sonucunu `?` ya da `catch` ile ele alın |
| `optional`'sız kütüphane ya da fonksiyon yok | program hiç başlamaz, denenen yerler yazılır | `optional` kullanın ya da kütüphaneyi programın `lib/` klasörüne koyun |
| Yüklenmemiş `optional` bloktan çağrı | thread ölür | her yoldan önce `load()` |
| Kapatılmış tutamacı kullanma | thread ölür | kapattıktan sonra kullanmayın; kapatmayı tek yerde yapın |
| `opt` olmayan yere `NULL` dönmesi | thread ölür | `NULL` dönebilen her dönüşü `opt<…>` yazın |
| C tipine sığmayan sayı; metinde sıfır baytı | thread ölür | çağırmadan önce aralığı ve metni denetleyin |
| C çağrısı uzun sürer | kimse ölmez, yalnız o thread bekler | süre sınırını kütüphanenin ayarıyla verin |
| C'nin içinde çökme: geçersiz adres, `abort()`, iki kez bırakma | program ölür, yakalanamaz | tutamacı tek yerden kapatın; güvenmediğiniz kütüphaneyi ayrı süreçte çalıştırın (§9) |
| İmza yanlış (eksik parametre, yanlış tip) | program ölür ya da sessizce yanlış sonuç | imzayı başlık dosyasından bakın; sarmalayıcıyı küçük girdiyle deneyin |
| C, büyük yığını da taşırır (sonsuz özyineleme) | program ölür | girdiyi sınırlayın |

"Thread ölür" satırları `main`'de olursa **program** ölür. Thread ölünce sahip olduğu tutamaçların
kapatıcıları çalışır. `lock` içinde ölürse mutex zehirlenir ve sonraki her `lock` panic verir.

C'nin içindeki çökme yakalanmaz, çünkü kütüphane programla aynı belleği kullanır: hangi bölümü bozduğu
bilinemez.

## 9. Güvenmediğiniz kütüphane: ayrı süreç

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

## 10. Bu sürümde olmayanlar

Geri çağrı (C'nin saQut fonksiyonunu çağırması), C'nin sakladığı tampon, struct'ı değerle geçirmek
(aşama 2); başlıktan üretici (aşama 3). Başka işletim sistemi thread'inden gelen geri çağrı, `va_list`,
Windows: yok.
