# saQut bakım kılavuzu (tek başına, yardımsız sürdürecek kişi için)

Sürüm 2.0.1. Bütün yollar depo köküne göredir, bütün komutlar depo kökünde çalıştırılır.
Komutların yanındaki **[denendi]** işareti, komutun bu ağaçta çalıştırılıp sonucunun görüldüğünü söyler.
İşaret yoksa komut betikten/iş akışından okunmuştur, denenmemiştir.

## 0. İlk gün: 10 dakikada
```
./build.sh                                   # yalnız build/saqut üretir
./build/saqut --version                      # [denendi] saqut 2.0.1
cmake --build build                          # test programlarının hepsini de derler
./build/saqut-tests sqt arithmetic_int       # [denendi] tek test: "2 checks, 1 programs, 0 failed"
```
Okuma sırası: `README.md` → `docs/LANGUAGE-SUMMARY.md` (dil) → `docs/ARCHITECTURE.md` (katmanlar) →
`docs/DECISIONS.md` (neden böyle; arayarak okunur) → `docs/PLAN.md` (açık işler ve sorular).

## 1. Depo haritası
| Yol | İçerik |
|---|---|
| `main.cpp` | `saqut` komutunun girişi |
| `src/driver/` | komut satırı (`CommandLine`, `Commands`, `*Command.cpp`), modül yükleme, AOT bağlama |
| `src/frontend/` | sözcük ve sözdizimi çözümleyici (LLVM'siz ayrı kütüphane) |
| `src/compiler/` | tip denetimi (`check/`) ve HeavyIR üretimi (`emit/`), sahiplik, uyarılar |
| `src/heavyir/` | ara dil 1: bellek sayımı açık; doğrulayıcı, `RcOpt*`, `Lower*` |
| `src/lightir/` | ara dil 2: LLVM'in sade alt kümesi |
| `src/backend/` | LightIR → LLVM IR, JIT (`Jit.cpp`), döngü geçişleri |
| `src/runtime/` | çalışma zamanı: bellek (`heap`, `rt`, `cycles`, `weak`), thread (`scheduler`, `threading`, `channel`, `mutex`), `ffi_*.cpp` (std'nin C++ gövdeleri), `http_*`, `net_*` |
| `src/language/` | LSP sunucusu |
| `src/debugger/` | DAP ve hata ayıklayıcı (`ptrace`) |
| `src/format/`, `src/lint/`, `src/lab/`, `src/profile/`, `src/docs/` | `fmt`, `lint`, `lab`, `bench --profile`, `docs` |
| `src/support/` | küçük ortaklar (`CompilerMutation.h` dahil) |
| `std/*.sqt` | standart kütüphane (derlemede ikiliye gömülür) |
| `tools/` | `GenerateForeign.cpp`: std bildirimlerinden C prototipi üretir; `tui` |
| `tests/` | bütün testler (bölüm 3) |
| `scripts/` | paketleme, mutasyon taramaları, ölçüm ve üretici betikler |
| `editors/vscode/` | VS Code eklentisi (0.2.9); laboratuvar paneli `editors/vscode/lab/` altında |
| `docs/` | belgeler; `docs/site/` sitenin kopyasıdır, **elle değiştirilmez** |
| `third_party/llhttp` | HTTP ayrıştırıcı (değiştirilmez) |

`pseudo/`, `examples/`, `bench/`, `benchmark/`: tasarım örnekleri, örnek programlar, ölçümler; derlemeye girmez.

## 2. Bir programın kaynaktan makine koduna yolu
`saqut run app.sqt` için sırayla:
1. `main.cpp` → `src/driver/CommandLine.cpp` (bayraklar) → `src/driver/SqtDriver.cpp` (boru hattının tamamı buradan okunur).
2. `src/driver/ModuleLoader.cpp`: dosyayı ve `import`ları yükler; std kaynakları `src/driver/StandardLibrary.cpp`.
3. `src/frontend/Lexer*.cpp` → `Parser*.cpp` → `SyntaxTree`.
4. `src/compiler/Check.cpp` → `check/` (giriş `ModuleDeclarer`, gövdeler `BodyChecker`, `Statements.cpp`,
   `ExpressionChecker.cpp`, `CallChecker.cpp`); sonra `Ownership*.cpp`, `InitializationOrder.cpp`, `CycleAnalysis`.
5. `src/compiler/Emit.cpp` → `emit/*Emitter.cpp`: **retain/release kararlarının hepsi burada**.
6. `src/heavyir/Builder*.cpp` HeavyIR'ı kurar; `Verifier*.cpp` denetler; `RcOpt*.cpp` gereksiz sayımı siler.
7. `src/heavyir/Lower*.cpp` → LightIR.
8. `src/backend/Lowering*.cpp` → LLVM IR; `Jit.cpp` eniyiler ve çalıştırır. `build` için `src/driver/AotBuild.cpp` + `Linker.cpp` (lld).
9. Çalışırken: `src/runtime/`.

Her aşamayı görmek **[denendi]**:
```
./build/saqut run app.sqt --dump-hir        # HeavyIR (--dump-hir-opt: rc-opt sonrası)
./build/saqut run app.sqt --dump-lir        # LightIR
./build/saqut ir app.sqt --fn main          # eniyilenmiş LLVM IR (--asm: assembly)
./build/saqut help dev                      # geliştirici bayraklarının tamamı
./build/saqut run tests/hir/fib.hir         # .hir/.lir doğrudan çalışır
```
Yanlış olan ilk aşamayı bulmak, hatanın hangi klasörde olduğunu söyler.

## 3. Derleme ve test tarifleri
### Derleme
LLVM bir kez derlenir (`scripts/ci/build-llvm.sh`, saatler sürebilir; ayrıntı `docs/BUILD.md`). `llvm-install-shared/`
başka yerdeyse `-DLLVM_DIR=<...>/lib/cmake/llvm` verin **[denendi]**.
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```
Ayrı derleme klasörleri: `-DSAQUT_ASAN=ON` (bellek hataları), `-DSAQUT_TSAN=ON` (veri yarışı), `-DSAQUT_UBSAN=ON`,
`-DSAQUT_MUTATION_TESTS=ON` (yalnız mutasyon). Hepsine ayrı `-B` klasörü verin.

### Hangi test neyi sınar
| Test | Ne | Tek başına / süzme |
|---|---|---|
| `tests/sqt/*.sqt` (`saqut-tests sqt`) | dilin davranışı; beklenti dosyanın başındaki yorumlarda | `./build/saqut-tests sqt ad` **[denendi]** (dosya adı parçası; `SAQUT_SQT_ONLY=ad` de çalışır; eşleşme yoksa ileti ve çıkış 2) |
| `tests/hir`, `neg-hir`, `rcopt` | ara dil ve doğrulayıcı (`; OUTPUT:` vb.) | `./build/saqut-tests hir ad` üçünde arar, `neg-hir ad` / `rcopt ad` yalnız birinde **[denendi]**; tek dosya `./build/saqut run tests/hir/fib.hir` **[denendi]** |
| `saqut-tests heap`, `http` | heap ayırıcı, HTTP ayrıştırıcı birim testleri | |
| `saqut-tests all` | hepsi + hata ayıklama sözleşmesi (`lldb` ister) | |
| `frontendtest` | sözcük/sözdizimi | `./build/frontendtest number_` **[denendi]** (ad parçası, büyük/küçük harf ayrımlı) |
| `saqut-language-tests` | tamamlama, tanıma git, üstüne gelme, uyarı | süzgeç yok **[denendi]** (saniyeler) |
| `saqut-debugger-tests` | hata ayıklayıcı motoru | `./build/saqut-debugger-tests values` **[denendi]** (adlar dosyanın sonundaki `kCases`) |
| `tests/lsp/test_*.py` | `saqut lsp` gerçek stdin/stdout | `python3 -B tests/lsp/test_lsp.py build/saqut -k test_error_is_reported` **[denendi]** |
| `tests/dap/test_dap.py` | `saqut dap` | `python3 -B tests/dap/test_dap.py build/saqut test_std_library_module` **[denendi]** |
| `tests/http.py` | `http` modülü | `python3 -I tests/http.py build/saqut <işlev adı\|client\|stream\|files\|shared>` |
| `tests/*.sh` (cli, check, lint, lab, profile, ffi...) | komutlar | `bash tests/lint.sh build/saqut` **[denendi]**, `bash tests/check.sh build/saqut` **[denendi]**; içinde süzgeç yok |
| `tests/aot_compare.py` | `run` ile `build` aynı mı | `python3 -I tests/aot_compare.py build/saqut <ad>` |

`ctest --test-dir build -N` 60 test takımını listeler; `ctest --test-dir build -R '^lint$'` birini koşar **[denendi]**;
`ctest --test-dir build --output-on-failure` hepsini (uzun).

### Yeni bir sqt testi
`tests/sqt/<konu>_<ad>.sqt` dosyası; üstüne beklenen çıktı satır satır `// OUTPUT: ...`. Başlıcaları:
`// ERROR: <ileti parçası>` (derleme hatası, sayısı tam tutmalı), `// PANIC:`, `// PANIC_AT:`, `// EXIT:`,
`// NO_LEAK`, `// DEBUG: on`. Tam liste: `tests/runner/SqtExpectations.h`.
Bilinen bir yönergeye benzeyen ama tanınmayan satır (`// NOLEAK`, `// OUTPUT 1`) testi düşürür (`unknown directive`).
Düşen test `expected:`, `got:`, ilk farklı satırın numarasını ve yineleme komutunu (`rerun:`) yazar.
`spawn` içeren programlar otomatik olarak bir de 4 işçiyle koşulur (`[4 workers]`).

### Mutasyon sistemi nedir
Kaynakta `if (compilerMutation() == 1441)` gibi satırlar **kasıtlı bozma anahtarlarıdır**. Normal derlemede
`compilerMutation()` sabit 0'dır; bu satırları okurken "`!= N` koşulu her zaman doğru, `== N` dalı hiç yok" diye okuyun.
`-DSAQUT_MUTATION_TESTS=ON` derlemesinde `SAQUT_COMPILER_MUTATE=N` o kuralı bozar ve **bir test düşmek zorundadır**
(testlerin gerçekten bir şey yakaladığının kanıtı). Numaranın anlamı `scripts/compiler_mutation.sh` başındaki listede,
hangi test grubuyla arandığı aynı dosyanın sonundaki `case` tablosunda. İkisini birden
`scripts/compiler_mutation.sh explain N` yazar (hiçbir şey koşmaz) **[denendi]**. Diğer aileler: `SAQUT_RCOPT_MUTATE`,
`SAQUT_BUILDER_MUTATE`, `SAQUT_FRONTEND_MUTATE` (her birinin betiği `scripts/` altında).
```
cmake -S . -B build-mutation -G Ninja -DCMAKE_BUILD_TYPE=Release -DSAQUT_MUTATION_TESTS=ON
cmake --build build-mutation --target saqut saqut-tests
ONLY="0 30" scripts/compiler_mutation.sh build-mutation/saqut      # 0 = denetim (temiz olmalı), 30 = bozuk
```
Bazı numaralar ASan derlemesini ister (betiğin ikinci argümanı). Tam tarama yalnız CI'da (10 parça).
Yeni kural eklerken mutasyon eklemek zorunlu değildir; eklerseniz numarayı `grep -rn "== <N>" src` ile boş olduğunu
görüp seçin, listeye ve `MUTATIONS` satırlarına yazın.

## 4. "Hata geldi, nereden başlarım"
Ortak ilk adım: hatayı gösteren **en küçük `.sqt`** dosyasını çıkarın; sonunda `tests/sqt/` altına test olarak girer.
`git log --oneline -- <dosya>` ve `grep -n "K-<sayı>" docs/DECISIONS.md` "bilerek mi böyle" sorusunu yanıtlar.

### 4.1 Yanlış çıktı
1. `-O0` ile koşun. Düzelirse sorun `backend/` eniyilemesinde (`ArrayLoopVersioning`, `CallbackInlining`) ya da
   eksik retain'dedir.
2. `--no-rc-opt` ile düzelirse: `src/heavyir/RcOpt*.cpp`.
3. `--dump-hir` → beklenen komutlar yoksa `compiler/emit/`; varsa `--dump-lir`, `ir --fn` ile aşağı inin.
4. Tip yanlış kabul ediliyorsa: `compiler/check/`.

### 4.2 Çökme (SIGSEGV) ya da beklenmeyen panic
- `panic: ... at dosya:satır:sütun` programın hatası ya da std'nin denetimidir; konum size yeter.
  **[denendi]** dizi dışı erişim `--debug`'sız da panic verir, çıkış 101.
- Sinyalle ölüyorsa: ASan derlemesiyle aynı programı koşun (`build-asan/saqut app.sqt`); en hızlı yol budur.
  `SAQUT_RT_CHECKS` çalışma zamanı denetimlerini açar (`src/runtime/rt.cpp`), `--alloc` için `saqut-tests --alloc=malloc`.
- Derleyici çöküyorsa: `gdb --args build/saqut check app.sqt` sonra `bt`. Sembol için `-DCMAKE_BUILD_TYPE=RelWithDebInfo`.

### 4.3 Sızıntı
Sızıntı varsa program **çıkış kodu 3** ile biter (testlerde "expected 0, got 3").
1. En küçük programa indirin; `--no-rc-opt` ile ve onsuz deneyin.
2. `--dump-hir` içinde o değerin `retain`/`release` satırlarını sayın. Kurallar: `docs/heavyir-ownership.md`.
3. Döngü oluşturan nesneler için `--dump-cycles`, `--cycles=off|manual`; kod `runtime/cycles.cpp`, `heavyir/CycleAnalysis.cpp`.

### 4.4 Thread takılması
- `all green threads are asleep (deadlock)` panic'i: program mantığı (bkz. `docs/FAILURES.md`).
- Takılıp mesaj vermiyorsa (biri ağda bekliyor olabilir): `timeout -s INT 30 ./build/saqut app.sqt`; sonra
  `gdb -p <pid>` → `thread apply all bt`.
- `SAQUT_WORKERS=1` ve `SAQUT_WORKERS=8` farkı yarış işaretidir. `SAQUT_SCHED_SEED=<sayı>` zamanlamayı
  tohumlar (`runtime/runqueue.cpp`). Yarış için TSan derlemesi; CI'da `tsan.yml`.
- Kod: `runtime/scheduler.cpp` (döngü), `threading.cpp`, `channel.cpp`, `mutex.cpp`, `watcher.cpp` (G/Ç bekleme), `blocking.cpp`.

### 4.5 LSP hatası
1. VS Code → Output → saQut: sunucu çökerse sürüm, sinyal, istek, belge, imleç ve yığın izi yazar (`language/CrashReport.cpp`).
2. Editörsüz yeniden üretin **[denendi]** (`hov.py`):
```python
import sys, pathlib
sys.path.insert(0, "tests/lsp")
from client import Server, uri_of
path = pathlib.Path(sys.argv[1]).resolve()
server = Server("build/saqut")
server.open(uri_of(path), path.read_text())
answer = server.request("textDocument/hover", {"textDocument": {"uri": uri_of(path)},
                        "position": {"line": 2, "character": 12}})   # satır/sütun 0'dan
print(answer.get("result"))
server.stop()
```
`python3 -B hov.py a.sqt`.
3. Dosyalar: istek dağıtımı `language/Queries.cpp`, cevaplar `AnalysisQueries.cpp`, tamamlama `Completion*.cpp`
   ve `CursorContext.cpp`/`RepairedText.cpp` (yarım yazılmış kod), imza `Signature*.cpp`, üstüne gelme `HoverText.cpp`.
4. İmleç soruları protokolsüz sınanır: `tests/language/*Tests.cpp` (`$1`, `$2` imleç işaretleri).

### 4.6 CI düştü
1. `gh run list` sonra `gh run view <id> --log-failed`.
2. İş adına göre: `test (release|asan)` → `[FAIL]` satırını arayın, aynı testi yerelde bölüm 3 ile koşun
   (asan için ASan derlemesi). `test (mutasyon-N)` → `ERROR: mutation X WAS NOT CAUGHT`: ya testiniz zayıfladı ya da
   mutasyon satırının etrafındaki kod taşındı; `ONLY="0 X"` ile yineleyin. `control is not clean` → normal bir test düşüyor.
3. `cpu` → `tests/cpu.sh`; `tsan` → rapordaki `SUMMARY: ThreadSanitizer` satırı; `package` → `tests/package.sh`
   ve paketteki yol/isim sızıntısı denetimi.
4. CI yalnız `v2`, `2.0.1`, `ci-deneme-*` dallarına push'ta ve PR'de koşar; başka dalda push sessiz kalır.

## 5. Adım adım örnekler
Üç örnek de depo kopyasında uygulanıp derlendi ve koşuldu **[denendi]**; kod örneklerdir, depoya girmedi.

### 5.1 std'ye fonksiyon eklemek (`math`)
0. **Ad var mı bakın:** `grep -n "cbrt" std/math.sqt`. `math` zengindir (`cbrt`, `hypot`, `sign`, `log1p` zaten var);
   yinelenen C++ gövdesi "redefinition of 'rt_math_…'" diye derlemeyi durdurur.
1. saQut ile yazılabiliyorsa yalnız `std/math.sqt` sonuna (stil kuralları: `docs/STYLE.md`):
```
// Whether the number is even.
export bool isEven(n : int) {
    return n % 2 == 0;
}
```
2. C/C++ gerekiyorsa `std/math.sqt`'ye gövdesiz bildirim:
```
export double tgamma(n : double) : rt_math_tgamma from "runtime";
```
   ve `src/runtime/ffi_math.cpp` içinde (`extern "C"` bloğunda) gövde:
```cpp
double rt_math_tgamma(double value) {
    stackHeadroom();
    return std::tgamma(value);
}
```
   Başka kayıt gerekmez: prototip ve JIT sembol tablosu `tools/GenerateForeign.cpp` ile üretilir. İmza uymazsa derleme,
   gövde yoksa bağlama hata verir. Sınırdan geçebilen tipler `compiler/check/ForeignDeclarations.cpp`'dedir.
3. Test `tests/sqt/math_is_even_tgamma.sqt`:
```
// OUTPUT: true
// OUTPUT: 24
import { isEven, tgamma } from "math";

int main() {
    print(isEven(0) as string);
    print(tgamma(5.0) as string);
    return 0;
}
```
4. ```
   cmake --build build
   ./build/saqut-tests sqt math_is_even                     # 2 checks, 0 failed
   bash tests/std_bodies.sh build/saqut                    # "imported but never used" uyarıları olağandır
   bash tests/docs.sh build/saqut
   ```
5. `docs.sh`, sayfada geçmeyen yeni std adını yakalar: `[FAIL] docs: std names not in the pages: tgamma`.
   Çözüm: site deposunda `math` sayfasına yazın, `scripts/update-docs.sh` (bölüm 6'daki uyarıyı okuyun).
6. `docs/CHANGELOG.md` satırı.

### 5.2 Yeni uyarı eklemek (`x = x;`)
1. `src/frontend/DiagnosticCodes.def` **sonuna** `DIAGNOSTIC_CODE(SelfAssignment)` (adlar değişmez, yalnız eklenir).
2. `src/compiler/check/Statements.cpp`, `checkAssignment`, tip hatası çıkışının hemen ardına:
```cpp
    const SyntaxNode &source = *node.children[1];
    if (program_.wantsWarnings && module_->index == 0 && node.text == "=" &&
        target.kind == NodeKind::Name && source.kind == NodeKind::Name && target.text == source.text)
        program_.warnings.push_back({frontend::Severity::Warning, DiagnosticCode::SelfAssignment,
                                     node.span,
                                     "`" + std::string(target.text) + "` is assigned to itself",
                                     "remove the line, or name the value that was meant"});
```
   `check`, `build` ve editör (LSP) uyarıyı kendiliğinden gösterir; `run` göstermez.
3. `tests/check.sh` içine durum (yakalaması gereken satır ve dokunmaması gereken komşu):
```
printf 'void main() {\n    let a : int = 1;\n    a = a;\n    a += a;\n    print(a as string);\n}\n' > self.sqt
run check self.sqt
file=self.sqt expect "a name assigned to itself" SelfAssignment "3 "
```
   `bash tests/check.sh build/saqut` → `44 checks, 0 failed`.
4. **Mutlaka `./build/saqut-language-tests` de koşun.** Bu örnekte 6 denetim düştü:
   `tests/sqt/globals_rc.sqt` `text = text`'i sayaç testi için bilerek yazıyor, dil testleri o dosyada "hiç tanı yok"
   bekliyor. Yani yeni uyarı gerçek bir karar ister (uyarı istisnası mı, test programı mı değişecek). Testi gevşetmeyin;
   önce `docs/PLAN.md`'ye soru yazın.

### 5.3 LSP özelliği düzeltmek (üstüne gelme metni)
1. Hatayı `tests/language/HoverTests.cpp`'ye imleç işaretli küçük programla yazın: `CHECK_EQ(hover(c, 2), "side : int");`
2. `cmake --build build --target saqut-language-tests && ./build/saqut-language-tests`. Düşen denetim şöyle görünür:
```
.../HoverTests.cpp:34: failed: hover(c, 2) == "side: int"
  got:      side : int
  expected: side: int
```
3. Metni üreten yer: `src/language/HoverText.cpp`; hangi düğümün seçildiği: `AnalysisQueries.cpp` / `Index*.cpp`.
4. Düzeltin, `saqut-language-tests` ve `python3 -B tests/lsp/test_lsp.py build/saqut` koşun (tamamı yaklaşık 4 dakika
   sürdü **[denendi]**; `-k <ad>` ile süzülür).
5. VS Code'da: `./build.sh` + "saQut: Restart Language Server".

## 6. Sürüm çıkarma
1. Sürüm numarası: `CMakeLists.txt` `project(saqut VERSION x.y.z ...)`. Eklenti: `editors/vscode/package.json`
   (`version`, eklenti değiştiyse). `tests/cli.sh` `--version`'ı CMake ile karşılaştırır.
2. `docs/CHANGELOG.md`: "Site" sütununda bekleyen satır kalmasın.
3. Site deposunda sayfaları güncelleyip commit'leyin, sonra `scripts/update-docs.sh --check <site deposu>`,
   farkları okuyun, sonra `--check`'siz. **Uyarı:** site kopyanız eskiyse betik `docs/site/`'ten yeni bölümleri
   sessizce siler; önce site deposunda `git pull` yapın ve sonucu `git diff --stat docs/site` ile inceleyin
   **[denendi: eski bir site kopyasıyla `--check` onlarca sayfayı farklı gösterdi]**.
   Betik, bir sayfa onda birden fazla kısalacaksa ya da bir `##` başlığı kaybedecekse hiçbir şey yazmaz ve sayfaları
   sayar; kayıp bilinçliyse `--force`. Daha küçük kayıpları yakalamaz, `git diff` yine okunmalı.
4. Yerelde paket (isteğe bağlı): `scripts/package.sh` (patchelf ister) → `tests/package.sh`.
5. `v2` (ya da sürüm dalı) push; `ci`, `tsan`, `package` yeşil olmalı. `package` yalnız listesindeki dosyalar
   değişince kendiliğinden koşar (`package.yml` `paths`); gerekirse `gh workflow run package.yml --ref <dal>`.
6. Dağıtılan dosya **CI'ın denediği dosyadır**: `gh run download <id> -n package -D cikti/`.
7. `gh release create vX.Y.Z cikti/*.tar.gz cikti/*.vsix --target <commit> --notes-file notlar.md`
   (`X.Y.Z` yerine sürüm, ör. `v2.0.1`; ön sürümde `--prerelease`). Etiketler silinmez, taşınmaz.
Yerel "bu bilgisayar için" kopya: `./release.sh` → `dist/saqut`.

## 7. Sık tuzaklar
- std'ye ad eklemeden önce `grep`; yinelenen C++ gövdesi derlemeyi durdurur.
- sqt ve dil testleri düşünce beklenen ve gerçek değeri yazar; kabuk ve Python testlerinde bazen beklenen değer
  yalnız test dosyasındadır.
- `llvm-install-shared/` yoksa CMake hata verir; başka yerdeyse `-DLLVM_DIR`.
- std'yi (`std/*.sqt`) değiştirince yeniden derleyin: ikiliye gömülüdür. Çalışan VS Code eski ikiliyi kullanır:
  "saQut: Restart Language Server".
- `run`/`check` std'nin yalnız kullanılan gövdelerini denetler; std hatasını `bash tests/std_bodies.sh build/saqut` yakalar.
- Testler kaynak yolunu derleme anında gömer: klasörü taşıyınca yeniden yapılandırın.
- Ad süzgeci `tests/*.sh`, Python ve dil testlerinde yoktur.
- Yeni `.hir` dosyası ekleyince `parser-golden` düşer: `python3 -I scripts/parser_golden.py --update build/saqut`.
  Bu komut beklentiyi yeniden yazar; yalnız davranış değişikliği bilinçliyse çalıştırın.
- `tests/sqt/cast_table_*.sqt` üretilmiştir (`scripts/gen_cast_tests.py`); elle düzeltmeyin.
- `runtime/*.cpp` içinde bildirimsiz dış işlev derleme hatasıdır: ya `RuntimeFunctions.def`'e ya std bildirimine yazılır.
- Kullanıcıya görünen metin ve kod yorumu İngilizce; tanı **kodları** (`DiagnosticCodes.def`) asla yeniden adlandırılmaz.
- Süre/bellek sınırlı testler meşgul makinede düşebilir; önce tek başına yineleyin.

## 8. Nerede ne belgeli
| Soru | Dosya |
|---|---|
| Dil nasıl davranır | `docs/LANGUAGE-SUMMARY.md`, `docs/site/*.md`, `saqut docs <konu>` |
| Neden böyle karar verildi | `docs/DECISIONS.md` (`K-`, `L-` numaraları; kod yorumları bunlara atıf yapar) |
| Açık iş ve sorular | `docs/PLAN.md` |
| Katmanlar, dosya haritası, test altyapısı | `docs/ARCHITECTURE.md` |
| Ara dil kuralları | `docs/heavyir-lowering.md`, `docs/heavyir-ownership.md` |
| Thread, döngü toplayıcı vb. tasarımlar | `docs/ADR.md` |
| Hata ayıklayıcı | `docs/heavyir-debug.md` |
| Neyin neyi öldürdüğü (panic, thread) | `docs/FAILURES.md` |
| Derleme | `docs/BUILD.md` |
| Kod stili | `docs/STYLE.md` |
| Sürümde ne değişti | `docs/CHANGELOG.md` |
