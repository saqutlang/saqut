#!/bin/bash
# Builds LLVM from source with the settings in docs/BUILD.md and installs it under llvm-install-shared/.
# The CI cache key is a digest of this file's content: if the commit or a setting changes, the cache is renewed.
# The extra things turned off (tests/examples/benchmarks) do not change the installed libraries; they only reduce build time and disk use.
# LLVM_TARGETS and LLVM_LIBXML2 change two settings; the release package needs neither the other targets nor libxml2.
set -euo pipefail
LLVM_TARGETS=${LLVM_TARGETS:-X86;AArch64;WebAssembly}
LLVM_LIBXML2=${LLVM_LIBXML2:-ON}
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
  -DLLVM_ENABLE_ZLIB=ON -DLLVM_ENABLE_ZSTD=ON -DLLVM_ENABLE_LIBXML2="$LLVM_LIBXML2" \
  -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF \
  -DLLVM_PARALLEL_LINK_JOBS=2 \
  -DLLVM_TARGETS_TO_BUILD="$LLVM_TARGETS" \
  -DCMAKE_INSTALL_PREFIX="$ROOT/llvm-install-shared"
cmake --build llvm/build-shared
cmake --install llvm/build-shared
rm -rf llvm/build-shared
