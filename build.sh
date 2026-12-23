#!/usr/bin/env bash
# Builds the compiler as a Release binary, build/saqut, and does nothing else. Run it again after
# every update; only what changed is compiled.   usage: ./build.sh
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

# LLVM is looked for here, then in the main checkout when this folder is a git worktree of it.
llvm=llvm-install-shared/lib/cmake/llvm
if [ ! -d "$llvm" ]; then
  common=$(git rev-parse --path-format=absolute --git-common-dir 2>/dev/null || true)
  llvm="${common%/.git}/$llvm"
fi
if [ ! -f "$llvm/LLVMConfig.cmake" ]; then
  echo "build.sh: there is no llvm-install-shared/; build LLVM once: scripts/ci/build-llvm.sh" >&2
  exit 1
fi

# CMake refuses a build/ whose folder was moved or copied: configure it from scratch
if [ -f build/CMakeCache.txt ] && ! grep -qxF "CMAKE_HOME_DIRECTORY:INTERNAL=$PWD" build/CMakeCache.txt; then
  rm -rf build/CMakeCache.txt build/CMakeFiles
fi

# every switch is written out: a build/ that was made for debugging or testing becomes a release too
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DLLVM_DIR="$(cd "$llvm" && pwd)" \
  -DSAQUT_ASAN=OFF -DSAQUT_TSAN=OFF -DSAQUT_MUTATION_TESTS=OFF -DSAQUT_EXPERIMENT=OFF >/dev/null
cmake --build build --target saqut
echo "Release build ready: $PWD/build/saqut"
