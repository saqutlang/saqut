#!/usr/bin/env bash
# Builds the release package dist/saqut-<version>-linux-x86_64.tar.gz: everything `saqut` needs
# except glibc (scripts/package/INSTALL.txt). Nothing is published.   usage: scripts/package.sh
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
root=$PWD
build=$root/build-package
fail() { echo "package.sh: $*" >&2; exit 1; }

# LLVM is looked for here, then in the main checkout when this folder is a git worktree of it.
llvm=${LLVM_DIR:-}
if [ -z "$llvm" ]; then
  llvm=$root/llvm-install-shared/lib/cmake/llvm
  if [ ! -d "$llvm" ]; then
    common=$(git rev-parse --path-format=absolute --git-common-dir)
    llvm=${common%/.git}/llvm-install-shared/lib/cmake/llvm
  fi
fi
[ -f "$llvm/LLVMConfig.cmake" ] || fail "there is no llvm-install-shared/ (scripts/ci/build-llvm.sh)"
llvm=$(cd "$llvm" && pwd)
prefix=$(cd "$llvm/../../.." && pwd)
for tool in patchelf strip cmake ninja; do command -v $tool >/dev/null || fail "$tool is needed"; done

cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DLLVM_DIR="$llvm" -DSAQUT_PACKAGE=ON \
  -DSAQUT_ASAN=OFF -DSAQUT_TSAN=OFF -DSAQUT_MUTATION_TESTS=OFF -DSAQUT_EXPERIMENT=OFF >/dev/null
cmake --build "$build" --target saqut ${JOBS:+-j "$JOBS"}

version=$(LD_LIBRARY_PATH=$prefix/lib "$build/saqut" --version | cut -d' ' -f2)
name=saqut-$version-linux-x86_64
stage=$build/stage/$name
rm -rf "$build/stage"
mkdir -p "$stage/bin" "$stage/lib/saqut/kit" "$stage/licenses"
libraries=$stage/lib/saqut

cp "$build/saqut" "$stage/bin/saqut"
cp "$build/libsaqutrt.a" "$build/libsaqutrt-profile.a" "$build/libsaqutrt-lab.a" "$libraries/"
cp "$build"/kit/* "$libraries/kit/"
cp -L "$prefix/bin/lld" "$libraries/ld.lld"

# every shared library saqut and lld load, except the three parts of glibc
needed=$(LD_LIBRARY_PATH=$prefix/lib ldd "$build/saqut" "$libraries/ld.lld")
grep -q 'not found' <<<"$needed" && fail "a library is missing: $needed"
awk '$2 == "=>" { print $1, $3 }' <<<"$needed" | sort -u -k1,1 | while read -r soname path; do
  case $soname in libc.so.6 | libm.so.6 | ld-linux-x86-64.so.2 | /*) continue ;; esac
  cp -L "$path" "$libraries/$soname"
done
chmod u+w "$libraries"/*.so*
# The C libraries of the std modules `sqlite`, `openssl` and `http` (zlib is in lib/saqut
# already). libssl and libcrypto are taken from one installation: libssl finds the libcrypto
# beside it by its RUNPATH. `run`
# looks here after the system and the program's folders; the folder is not on the binary's search
# path, so these never come before the system's.
mkdir "$libraries/ffi"
for soname in libsqlite3.so.0 libcrypto.so.3 libssl.so.3; do
  path=$(PATH=$PATH:/sbin ldconfig -p | awk -v name="$soname" '$1 == name && /x86-64/ && !found { print $NF; found = 1 }')
  [ -n "$path" ] || fail "$soname is not installed"
  cp -L "$path" "$libraries/ffi/$soname"
  # and what it needs besides glibc and what saqut brings itself
  while read -r dependency where; do
    case $dependency in libc.so.6 | libm.so.6 | ld-linux-x86-64.so.2 | /*) continue ;; esac
    [ -e "$libraries/$dependency" ] || cp -L "$where" "$libraries/ffi/$dependency"
  done < <(ldd "$path" | awk '$2 == "=>" { print $1, $3 }')
done
chmod u+w "$libraries"/ffi/*.so*
for library in "$libraries"/ffi/*.so*; do patchelf --set-rpath '$ORIGIN' "$library"; done

# their RUNPATH points into the LLVM install; the search path of bin/saqut serves them all
for library in "$libraries"/*.so*; do patchelf --remove-rpath "$library"; done
patchelf --remove-rpath "$libraries/ld.lld"

# saqut keeps its symbol table: the debugger names the runtime function a thread waits in from it
strip --strip-debug "$stage/bin/saqut"
strip --strip-unneeded "$libraries"/*.so* "$libraries"/ffi/*.so* "$libraries/ld.lld"
strip --strip-debug "$libraries"/kit/* "$libraries/libsaqutrt.a" \
  "$libraries/libsaqutrt-profile.a" "$libraries/libsaqutrt-lab.a"

# licences: of saQut, of what is in lib/saqut, and of the start files and libraries of the kit
cp LICENSE "$stage/"
licence() { # name in the package, candidates
  local target=$stage/licenses/$1 candidate
  shift
  for candidate in "$@"; do
    if [ -f "$candidate" ]; then cp -L "$candidate" "$target"; return; fi
  done
  fail "no licence text for $(basename "$target") (looked for: $*)"
}
share=/usr/share
licence LLVM.txt "$prefix/../llvm/LICENSE.TXT" $share/licenses/llvm/LICENSE $share/doc/llvm/copyright
licence lld.txt "$prefix/../llvm/lld/LICENSE.TXT" $share/licenses/lld/LICENSE $share/doc/lld/copyright
licence GCC-RUNTIME-LIBRARY-EXCEPTION.txt $share/licenses/libstdc++/RUNTIME.LIBRARY.EXCEPTION \
  $share/licenses/gcc/RUNTIME.LIBRARY.EXCEPTION $share/doc/libstdc++6/copyright
licence GPL-3.0.txt $share/licenses/spdx/GPL-3.0-only.txt $share/common-licenses/GPL-3
licence LGPL-2.1.txt $share/licenses/spdx/LGPL-2.1-only.txt $share/common-licenses/LGPL-2.1
# compiled into saqut and into every program that imports `http`
licence llhttp.txt third_party/llhttp/LICENSE
for soname in "$libraries"/*.so* "$libraries"/ffi/*.so*; do
  case $(basename "$soname") in
    libsqlite3.so*) licence SQLite.txt $share/doc/libsqlite3-0/copyright $share/licenses/sqlite/license.txt ;;
    libcrypto.so* | libssl.so*) licence OpenSSL.txt $share/doc/libssl3/copyright $share/licenses/openssl/LICENSE.txt $share/licenses/spdx/Apache-2.0.txt ;;
    libbrotli*) licence brotli.txt $share/licenses/brotli/LICENSE $share/doc/libbrotli1/copyright ;;
    libz.so*) licence zlib.txt $share/licenses/zlib/LICENSE $share/licenses/zlib-ng/LICENSE.md $share/doc/zlib1g/copyright ;;
    libzstd.so*) licence zstd.txt $share/licenses/zstd/LICENSE $share/doc/libzstd1/copyright ;;
    libxml2.so*) licence libxml2.txt $share/licenses/libxml2/Copyright $share/doc/libxml2/copyright ;;
    libicuuc.so*) licence ICU.txt $share/licenses/icu/LICENSE $share/doc/libicu-dev/copyright ;;
    libLLVM* | liblld* | libstdc++.so* | libgcc_s.so* | libicudata.so*) ;;
    *) fail "no licence is listed for $(basename "$soname")" ;;
  esac
done

# the VS Code extension needs node and the packages of its lock file
if command -v npm >/dev/null && editors/vscode/build.sh >"$build/vsix.log" 2>&1; then
  cp editors/vscode/*.vsix "$stage/"
else
  echo "package.sh: WARNING: the VS Code extension was not built (see $build/vsix.log)" >&2
fi

# the newest glibc symbol version anything in the package (or a program it builds) asks for
glibc=$({ objdump -T "$stage/bin/saqut" "$libraries"/*.so* "$libraries"/ffi/*.so* "$libraries/ld.lld"
          nm "$libraries/libsaqutrt.a" "$libraries/libsaqutrt-lab.a" "$libraries"/kit/*.a 2>/dev/null; } |
  grep -o 'GLIBC_2\.[0-9.]*' | sort -Vu | tail -1)
sed -e "s/@VERSION@/$version/g" -e "s/@GLIBC@/${glibc#GLIBC_}/g" scripts/package/INSTALL.txt >"$stage/INSTALL.txt"

# no path and no name of this machine may be in any file of the package
forbidden=("$root" "$prefix" "$HOME" /home/)
user=$(id -un)
# (a build server's account is a common word, not a person)
[ -n "${CI:-}" ] || case saqut in *"$user"*) ;; *) forbidden+=("$user") ;; esac
patterns=$(printf '%s\n' "${forbidden[@]}")
unpacked=$build/scan
rm -rf "$unpacked" && mkdir -p "$unpacked"
for vsix in "$stage"/*.vsix; do
  [ -f "$vsix" ] && unzip -q "$vsix" -d "$unpacked"
done
leaks=0
while IFS= read -r -d '' file; do
  if found=$(strings -a -n 4 "$file" | grep -F -m3 -e "$patterns"); then
    echo "package.sh: ${file#"$build"/} holds: $found" >&2
    leaks=1
  fi
done < <(find "$stage" "$unpacked" -type f -print0)
[ "$leaks" = 0 ] || fail "the package holds paths or names of this machine"

mkdir -p dist
tar -C "$build/stage" --owner=0 --group=0 --numeric-owner --sort=name -czf "dist/$name.tar.gz" "$name"
echo "package ready: $root/dist/$name.tar.gz"
echo "  packed $(du -h "dist/$name.tar.gz" | cut -f1), unpacked $(du -sh "$stage" | cut -f1), glibc ${glibc#GLIBC_} or newer"
