# Derleme

## Gereksinimler
Linux, CMake ≥ 3.16, Ninja, C++20 derleyici (g++), Python 3 (betikler için).

## LLVM
- Sürüm: **LLVM 23.1.3** (`llvm-project` commit `21ef2ddb8060`). LLVM çekirdeği + **lld** gerekir (clang yok). `saqut build` AOT çıktısını her zaman bu lld ile bağlar (`llvm-install-shared/bin/ld.lld`); bulunamazsa hata verir, sistem ld'sine düşmez (Ubuntu ld 2.42 `.debug_str_offsets`'i bozuyordu, #308).
- `CMakeLists.txt` LLVM'i yalnızca `llvm-install-shared/` içinden arar (`NO_DEFAULT_PATH`); bu dizin repoda yoktur.
- Kurulu `LLVMConfig.cmake` ayarları: Release, assertions kapalı, **RTTI kapalı**, hedefler `X86;AArch64;WebAssembly`, paylaşımlı kütüphaneler.

### llvm-install-shared/ kurulumu
Repo kökünde:
```
git clone https://github.com/llvm/llvm-project.git llvm
git -C llvm checkout 21ef2ddb8060
cmake -S llvm/llvm -B llvm/build-shared -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_SHARED_LIBS=ON \
  -DLLVM_ENABLE_PROJECTS=lld \
  -DLLVM_ENABLE_RTTI=OFF \
  -DLLVM_ENABLE_ASSERTIONS=OFF \
  -DLLVM_TARGETS_TO_BUILD="X86;AArch64;WebAssembly" \
  -DCMAKE_INSTALL_PREFIX="$PWD/llvm-install-shared"
cmake --build llvm/build-shared
cmake --install llvm/build-shared
```
Not: Bu komut mevcut kurulumun `LLVMConfig.cmake` değerlerinden çıkarıldı; orijinal derleme dizini kalmadığı için birebir yeniden derleme **doğrulanmadı**.

## saQut
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/saqut-tests all

# ASan'lı
cmake -S . -B build-asan -G Ninja -DSAQUT_ASAN=ON
cmake --build build-asan
./build-asan/saqut-tests all
```
Tek test (dosya adının bir parçası yeter; eşleşme yoksa çıkış 2):
```
./build/saqut-tests sqt arithmetic_int     # tests/sqt; SAQUT_SQT_ONLY=ad de çalışır
./build/saqut-tests hir fib                # tests/hir, neg-hir, rcopt; yalnız biri için neg-hir / rcopt
./build/frontendtest number_
ctest --test-dir build -R '^lint$'
```
Ayrıntı: [MAINTENANCE.md](MAINTENANCE.md).

Test paketi 120 sn'yi aşabilir. Kararlar: [DECISIONS.md](DECISIONS.md).
