# SDL3 modülü: imza taslağı (onay bekliyor, kod yok)

`examples/ffi/sdl.sqt`. Kütüphaneler: `libSDL3.so.0`, yazı için `libSDL3_ttf.so.0`.

## Kullanım

```saqut
import { openWindow, openFont, rgb, Window, Font, Event, EventKind, Color } from "sdl.sqt";

Result<void> work() {
    let window : Window = openWindow("Deneme", 800, 600)?;
    let font : Font = openFont("NotoSans-Regular.ttf", 18.0)?;
    let clicks : int = 0;
    while (window.isOpen()) {
        for (const event : Event in window.waitEvents(1000)) {
            if (event.kind == EventKind.Close) {
                window.close();
            }
            if (event.kind == EventKind.MouseDown) {
                clicks += 1;
            }
        }
        if (window.isOpen()) {
            window.clear(rgb(30, 30, 30));
            window.fillRect({x = 20.0, y = 20.0, width = 200.0, height = 48.0}, rgb(255, 120, 40));
            window.drawText(font, "Tıklama: " + (clicks as string), 32.0, 32.0, rgb(0, 0, 0));
            window.present()?;
        }
    }
    font.close();
    return;
}
```

## İlk dilim

```saqut
// ---- pencere
Result<Window> openWindow(title : string, width : int, height : int)
Result<Window> openWindow(title : string, width : int, height : int, options : WindowOptions)
struct WindowOptions { resizable : opt<bool>; vsync : opt<bool>; minWidth : opt<int>; minHeight : opt<int>; }

class Window {
    bool isOpen()                          // close() çağrılana kadar true
    void close()                           // ikinci çağrı zararsız
    Event[] events()                       // birikenler; beklemez (oyun, animasyon)
    Event[] waitEvents(timeout : int)      // olay gelene ya da süre (ms) dolana kadar uyur (arayüz)
    Size size()                            // çizim koordinatlarıyla
    double scale()                         // yüksek yoğunluklu ekranda 1.25, 2.0 …
    void setTitle(title : string)

    void clear(color : Color)
    void fillRect(area : Rect, color : Color)
    void fillRects(areas : Rect[], color : Color)      // tek C çağrısı
    void drawRect(area : Rect, color : Color)          // yalnız kenar
    void drawLine(x1 : double, y1 : double, x2 : double, y2 : double, color : Color)
    void drawText(font : Font, text : string, x : double, y : double, color : Color)
    void setClip(area : opt<Rect>)                     // dışına çizilmez; null kaldırır
    Result<void> present()                             // kareyi gösterir
}

// ---- yazı
Result<Font> openFont(path : string, size : double)
class Font {
    Size measure(text : string)
    int fit(text : string, width : double)     // genişliğe sığan karakter sayısı (imleç, satır bölme)
    double lineHeight()
    void close()
}

// ---- olaylar
enum EventKind { Close, Resized, Exposed, FocusGained, FocusLost, MouseMove, MouseDown, MouseUp,
                 MouseWheel, MouseLeave, KeyDown, KeyUp, Text, Wake }
struct Event {
    kind : EventKind;
    x : double; y : double;                    // fare
    wheelX : double; wheelY : double;
    button : MouseButton; clicks : int;        // 2: çift tıklama
    key : Key; repeat : bool;
    shift : bool; ctrl : bool; alt : bool;
    text : string;                             // yazılan metin (Türkçe harfler dahil)
}
enum MouseButton { None, Left, Middle, Right, Other }
enum Key { Unknown, Enter, Escape, Backspace, Delete, Tab, Space, Left, Right, Up, Down, Home, End,
           PageUp, PageDown, F1, … F12, A, … Z, Digit0, … Digit9 }
void wakeWindow(window : long)                 // her thread'den çağrılır; waitEvents `Wake` ile döner
                                               // numarayı window.id() verir

struct Rect { x : double; y : double; width : double; height : double; }
struct Size { width : double; height : double; }
struct Color { red : byte; green : byte; blue : byte; alpha : byte; }
Color rgb(red : int, green : int, blue : int)
Color rgba(red : int, green : int, blue : int, alpha : int)
```

Sonraki dilimler: resim (`Texture`), imleç biçimi, pano, dosya bırakma, metin girişi kutusunun yeri (IME); sonra ses ve oyun kolu.

## Neden böyle

- **Döngü geliştiricinindir**, callback yoktur (kullanıcı). `onClick` bu döngünün üstüne saQut ile kurulur.
- **Kapatma düğmesi pencereyi kapatmaz**, `Close` olayı verir: program "kaydedilsin mi?" diye sorabilir.
- **`waitEvents` arayüz içindir:** olay yokken işlemci harcanmaz. Beklerken öteki thread'ler çalışır.
- **`wakeWindow`:** ağdan ya da hesaptan sonuç getiren thread uyuyan pencereyi uyandırır; yoksa sonuç fare oynayana kadar görünmez. Pencerenin kendisi değil numarası gönderilir.
- **Thread güvenliği:** `Window` ve `Font` class'tır, başka thread'e gönderilemez (derleme hatası). `openWindow` `main` dışında `Error` verir.
- **Çok pencere:** SDL'nin olay kuyruğu ortaktır; modül olayları pencerelere dağıtır.
- **Çizim fonksiyonları `Result` vermez:** her satıra `?` yazılmasın diye hata tutulur, `present()` bildirir.
- **SDL'nin union'ı dışarı çıkmaz:** `Event` düz struct'tır; ilgisiz alanlar sıfır ya da boştur.
- **Kapanış:** pencere kapanınca çizicisi ve ona bağlı yazı önbelleği de kapanır. Kapalı pencereye çizim zararsızdır, `present()` `Error` verir. `main` panic verirse tutamaçlar ters sırayla kapanır.
- **Yazı önbelleği:** SDL_ttf'in çizici metin motoru kullanılır; aynı font ve metin her karede yeniden hazırlanmaz. Önbelleğin sınırı olur.
- **Koordinat `double`dır ve mantıksaldır:** yüksek yoğunluklu ekranda düzen aynı kalır, yazı `scale()` ile keskin çizilir.
