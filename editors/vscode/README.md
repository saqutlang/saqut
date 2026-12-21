# saQut VS Code eklentisi (sözdizimi renklendirme)

`.sqt` dosyaları için yalnız TextMate dilbilgisi. LSP yok.

## Kurulum
```
editors/vscode/build.sh          # paketle (vsce, olmazsa elle zip) + code'a kur + doğrula
editors/vscode/build.sh --test   # önce dilbilgisi testini koşar
```
Güncelleme için aynı betik (`--force` ile üzerine kurar). `.vsix`, `node_modules` commit edilmez.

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
`cd test && npm install && node tokenize.js`: seçili satırlarda scope doğrular, `pseudo/`, `std/`, `tests/sqt/` altındaki tüm `.sqt` dosyalarını tokenize eder.

## Bilinen eksikler
- LSP, tanıma git, tanı yok; anlamsal renk yok.
- Tip/değişken ayrımı yalnız büyük harf sezgisiyle (küçük harfli tip adı ya da büyük harfli sabit yanlış renklenir).
- Fonksiyon rengi `ad(` sezgisi; değişken/alan/parametre renklenmez (düz metin).
- Blok yorum yok (dilde yok). Kapsam/`spawn`/`detached` yalnız öneri belgelerinde geçer.
- Anahtar sözcükler `pseudo/` ve `std/`'den çıkarıldı; yeni sözcük eklenince dilbilgisi elle güncellenir.
