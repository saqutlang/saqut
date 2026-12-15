#!/bin/bash
# LLVM'i docs/BUILD.md'deki ayarlarla kaynaktan derleyip llvm-install-shared/ altına kurar.
# CI önbellek anahtarı bu dosyanın içeriğinin özetidir: commit veya ayar değişirse önbellek yenilenir.
# Ek kapatılan şeyler (test/örnek/benchmark) kurulan kütüphaneleri değiştirmez, yalnızca derleme süresini ve diski azaltır.
set -euo pipefail
LLVM_COMMIT=21ef2ddb806006eba611b8a769ae72e5f86f9418
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
if [ ! -d llvm/.git ]; then
  git init -q llvm
  git -C llvm remote add origin https://github.com/llvm/llvm-project.git
fi
git -C llvm fetch -q --depth 1 origin "$LLVM_COMMIT"
git -C llvm checkout -q FETCH_HEAD
cmake -S llvm/llvm -B llvm/build-shared -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_SHARED_LIBS=ON \
  -DLLVM_ENABLE_PROJECTS=lld \
  -DLLVM_ENABLE_RTTI=OFF \
  -DLLVM_ENABLE_ASSERTIONS=OFF \
  -DLLVM_ENABLE_ZLIB=ON -DLLVM_ENABLE_ZSTD=ON -DLLVM_ENABLE_LIBXML2=ON \
  -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF \
  -DLLVM_PARALLEL_LINK_JOBS=2 \
  -DLLVM_TARGETS_TO_BUILD="X86;AArch64;WebAssembly" \
  -DCMAKE_INSTALL_PREFIX="$ROOT/llvm-install-shared"
cmake --build llvm/build-shared
cmake --install llvm/build-shared
rm -rf llvm/build-shared
