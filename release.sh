#!/usr/bin/env bash
# Builds the current code and copies saqut with its LLVM libraries to dist/, for this computer.
# The package for other computers is made by scripts/package.sh.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
./build.sh
rm -f dist/saqut
mkdir -p dist/lib
cp build/saqut dist/
ldd build/saqut | awk '/libLLVM/ {print $3}' | xargs -I{} cp -L {} dist/lib/
patchelf --set-rpath '$ORIGIN/lib' dist/saqut
echo "ready: $PWD/dist/saqut ($(dist/saqut --version))"
