mkdir -p dist/lib
cp build/saqut dist/
ldd build/saqut | awk '/libLLVM/ {print $3}' | xargs -I{} cp -L {} dist/lib/
patchelf --set-rpath '$ORIGIN/lib' dist/saqut