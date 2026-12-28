# saQut VS Code eklentisi

`.sqt` için renklendirme, dil sunucusu (`saqut lsp`: tanılar, tanıma git, üstüne gelince bilgi,
kullanımlar, anahat, otomatik importlu tamamlama, imza yardımı, "import et" hızlı düzeltmesi), "Run File" ve hata ayıklama (`saqut dap`).

Dil sunucusu ayrıca: imleçteki adın dosyadaki kullanımlarını boyar; "Go to Type Definition" ve
"Go to Implementations"; projede sembol arama (Ctrl+T); katlama ve seçimi büyütme; parametre adı ve
yazılmayan tip ipuçları; anlamsal renk; "Format Selection"; çağrı hiyerarşisi; `import` yolunun
bağlantısı; `;` ekleme, kullanılmayan `import`'u silme ve yok sayılan `Result`'ı `catch` ya da `?` ile
ele alma hızlı düzeltmeleri.

## Kurulum
1. `saqut`'u derleyin ve PATH'e koyun (ya da `saqut.path` ayarına mutlak yolunu yazın).
2. Paketi üretip kurun (yalnız paketlerken `npm` ve ağ gerekir; kurulan `.vsix` kendi başına çalışır):
```
editors/vscode/build.sh --install   # .vsix üretir ve code'a kurar
editors/vscode/build.sh             # yalnız .vsix üretir
editors/vscode/build.sh --test      # önce testler
```
3. VS Code'da bir `.sqt` dosyası açın.

## Komutlar ve ayar
- `saQut: Run File` (başlık çubuğundaki ▷): dosyayı kaydeder ve terminalde `saqut <dosya>` koşar.
- `saQut: Measure in Laboratory` (başlık çubuğundaki deney şişesi): dosyayı kaydeder, `saqut lab
  <dosya> --live` ile koşar ve yan sütunda paneli açar: süre, thread, bellek; zaman şeridi (bellek,
  işçiler, bekleyen thread'ler); alev grafiği (tıklayınca yakınlaşır ve satırı açar; ok tuşları,
  Enter, Escape); kanal, mutex ve C çağrısı tabloları. Programın çıktısı ve girdisi terminaldedir.
  "Stop" ya da paneli kapatmak süreci durdurur. Ölçüm bitince fonksiyonların üstünde
  "N calls, X ms" yazar; dosya değişince ya da `saQut: Clear Measurement Labels` ile gider.
  Sınırlar: çağıranın içine gömülen (inline) fonksiyon grafikte ve satır üstünde görünmez
  ("Text Report" sayar); mutex'ler tek tek değil, kilidi alan fonksiyona göre listelenir.
- `saQut: Restart Language Server`: `saqut`'u yeniden derledikten sonra.
- `saqut.path`: çalıştırılacak ikili: mutlak yol, açılan klasöre göre yol (`./build/saqut`; bu repoda
  `.vscode/settings.json` böyle ayarlı) ya da PATH'teki ad (varsayılan: `saqut`).
- `saqut.inlayHints.parameterNames`, `saqut.inlayHints.types` (varsayılan açık): satır içi ipuçları.
  Hepsini kapatmak için VS Code'un `editor.inlayHints.enabled` ayarı.
- F5: `launch.json` yoksa açık dosyayı hata ayıklayıcıda çalıştırır (`program`, `args`, `cwd`,
  `stopOnEntry`). `saqut dap` içeren bir `saqut` ikilisi gerekir.

Standart kütüphane dosyaları diskte yoktur; `saqut-std:/array.sqt` gibi salt okunur açılır.

## Scope tablosu (hepsi `.saqut` ile biter; varsayılan renkler `package.json` → `configurationDefaults`)
| Öğe | Scope |
|---|---|
| `if else while for in switch case default break continue return yield catch scope spawn detached` | `keyword.control.saqut` |
| `public private protected virtual override export isolated` | `storage.modifier.saqut` |
| `let const class struct enum interface extends implements import from type self` | `keyword.other.declaration.saqut` |
| `new as` | `keyword.operator.word.saqut` |
| `copy move share lock` | `keyword.other.ownership.saqut` |
| `this super` | `variable.language.saqut` |
| `byte int uint long ulong double bool string void` | `storage.type.primitive.saqut` |
| `opt Result mutex shared atomic weak Channel Actor` | `support.type.builtin.saqut` |
| Büyük harfle başlayan ad (sınıf, struct, enum, generic `T`) | `entity.name.type.saqut` |
| sayılar (onluk, `0x`, `0b`, ondalık, `e`) | `constant.numeric.*.saqut` |
| `"..."` ve kaçışlar | `string.quoted.double.saqut`, `constant.character.escape.saqut` |
| `true false null` | `constant.language.saqut` |
| `as<wrap>` kipi | `constant.other.conversion-mode.saqut` |
| `ad(` (tanım ve çağrı) | `entity.name.function.saqut` |
| `__ad` gizli ilkel | `support.function.hidden.saqut` |
| `// OUTPUT:`, `// ERROR:`, `// PANIC:` ... | `keyword.other.directive.saqut` (yorumun içinde) |
| `// ...` | `comment.line.double-slash.saqut` |

Renkleri ezmek için kendi `editor.tokenColorCustomizations` ayarına aynı scope'lar yazılır.

## Test
`cd test && npm install && node tokenize.js` (renklendirme), `node test/extension.js` (eklenti), `node test/lab.js` (laboratuvar verisi): seçili satırlarda scope doğrular, `pseudo/`, `std/`, `tests/sqt/` altındaki tüm `.sqt` dosyalarını tokenize eder.
`node test/vscode.js` (`build.sh --test` de koşar): kurulu `code` ile penceresiz ve geçici profilde tanı, tanım, tamamlama, otomatik import, imza yardımı, Run File ve F5'i dener; `saqut` için `SAQUT_UNDER_TEST`, yoksa `build-release/saqut`.

## Bilinen eksikler
- Tip/değişken ayrımı yalnız büyük harf sezgisiyle (küçük harfli tip adı ya da büyük harfli sabit yanlış renklenir).
- Dil sunucusu yokken fonksiyon rengi `ad(` sezgisidir; değişken/alan/parametre renklenmez.
- Blok yorum yok (dilde yok). Kapsam/`spawn`/`detached` yalnız öneri belgelerinde geçer.
- Anahtar sözcükler `pseudo/` ve `std/`'den çıkarıldı; yeni sözcük eklenince dilbilgisi elle güncellenir.
