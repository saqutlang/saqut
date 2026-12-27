#!/bin/bash
# The release package on a machine without a toolchain: unpacked into an empty directory and run
# with an empty environment and an empty PATH. `strace` shows which files it reads; `bwrap` runs it
# in a root that holds nothing but glibc and the package.
# usage: tests/package.sh [dist/saqut-<version>-linux-x86_64.tar.gz]
repository=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
archive=$(realpath "${1:-$(ls -t "$repository"/dist/saqut-*.tar.gz | head -1)}")
[ -f "$archive" ] || { echo "package.sh: no archive: run scripts/package.sh first" >&2; exit 2; }
WORK=$(mktemp -d)
trap 'chmod -R u+w "$WORK"; rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] package: $1: $3"; failures=$((failures + 1)); fi
}
mkdir unpacked empty-path programs
tar -xzf "$archive" -C unpacked || exit 1
package=$(echo "$WORK"/unpacked/saqut-*)
# nothing of this shell reaches saqut: no variables, no tools on the PATH
bare() { env -i PATH="$WORK/empty-path" "$@"; }

cd programs || exit 1
printf 'int main() { print("hello"); return 3; }\n' > app.sqt
printf 'int main() {\n    let z : int = 0;\n    return 1 / z;\n}\n' > panic.sqt
printf 'int main() { let a : int = ; return 0; }\n' > bad.sqt
printf 'import { sqrt } from "math";\nvoid w() { print(sqrt(16.0) as string); }\nint main() { spawn w(); return 0; }\n' > threads.sqt

# every command; `$1` is the saqut to call, `$2` names the layout in the messages
commands() {
  local saqut=$1 where=$2 out code
  out=$(bare "$saqut" --version 2>&1); [[ "$out" == "saqut "* ]]; check "$where: --version" $? "$out"
  out=$(bare "$saqut" run app.sqt 2>&1); code=$?; [ "$code" = 3 ] && [ "$out" = hello ]; check "$where: run" $? "$code $out"
  out=$(bare "$saqut" check app.sqt 2>&1); code=$?; [ "$code" = 0 ] && [ -z "$out" ]; check "$where: check" $? "$code $out"
  out=$(bare "$saqut" check bad.sqt 2>&1); code=$?; [ "$code" = 1 ] && [[ "$out" == *"bad.sqt:1:"* ]]; check "$where: check an error" $? "$code $out"
  rm -f app.elf threads.elf debug.elf
  out=$(bare "$saqut" build app.sqt -o app.elf 2>&1); code=$?; [ "$code" = 0 ] && [ -z "$out" ]; check "$where: build" $? "$code $out"
  out=$(bare ./app.elf 2>&1); code=$?; [ "$code" = 3 ] && [ "$out" = hello ]; check "$where: the built program" $? "$code $out"
  out=$(bare "$saqut" build threads.sqt -o threads.elf 2>&1 && bare ./threads.elf 2>&1); code=$?; [ "$code" = 0 ] && [ "$out" = 4 ]; check "$where: threads and libm in a built program" $? "$code $out"
  out=$(bare "$saqut" build app.sqt -o debug.elf --debug 2>&1 && bare ./debug.elf 2>&1); code=$?; [ "$code" = 3 ]; check "$where: build --debug" $? "$code $out"
  out=$(bare "$saqut" bench app.sqt 2>&1); [[ "$out" == *"exit code 3"* ]]; check "$where: bench of a failing program" $? "$out"
  out=$(bare "$saqut" bench threads.sqt 2>&1); code=$?; [ "$code" = 0 ] && [[ "$out" == *median* ]]; check "$where: bench" $? "$code $out"
  rm -f lab.txt
  out=$(bare "$saqut" lab app.sqt -o lab.txt 2>&1); code=$?; [ "$code" = 3 ] && [ "$out" = hello ] && grep -q '^call tree' lab.txt; check "$where: lab" $? "$code $out"
  out=$(bare "$saqut" lab threads.sqt 2>&1); code=$?; [ "$code" = 0 ] && [[ "$out" == *"saQut lab report"* && "$out" == *"call tree"* ]]; check "$where: lab of threads, to stderr" $? "$code ${out:0:300}"
  out=$(bare "$saqut" exec '6 * 7' 2>&1); [ "$out" = 42 ]; check "$where: exec" $? "$out"
  out=$(bare "$saqut" ir app.sqt 2>&1); [[ "$out" == *"define "* ]]; check "$where: ir" $? "${out:0:300}"
  out=$(bare "$saqut" ir app.sqt --asm 2>&1); [[ "$out" == *"sqt.main:"* ]]; check "$where: ir --asm" $? "${out:0:300}"
  out=$(bare "$saqut" docs fs 2>&1); code=$?; [ "$code" = 0 ] && [[ "$out" == $'fs\n=='* ]]; check "$where: docs" $? "$code ${out:0:300}"
  local request='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"capabilities":{}}}'
  out=$(printf 'Content-Length: %s\r\n\r\n%s' "${#request}" "$request" | bare "$saqut" lsp 2>&1)
  [[ "$out" == *'"capabilities"'* ]]; check "$where: lsp answers initialize" $? "${out:0:300}"
}
commands "$package/bin/saqut" "unpacked"

# a panic of the stripped binary and of a built program still names the line
out=$(bare "$package/bin/saqut" run panic.sqt 2>&1); [[ "$out" == *"division by zero"*"panic.sqt:3:"* ]]; check "panic location under run" $? "$out"
bare "$package/bin/saqut" build panic.sqt -o panic.elf; out=$(bare ./panic.elf 2>&1); [[ "$out" == *"panic.sqt:3:"* ]]; check "panic location in a built program" $? "$out"
if command -v llvm-dwarfdump >/dev/null; then
  out=$(llvm-dwarfdump --verify debug.elf 2>&1); check "DWARF of a built program" $? "${out: -600}"
fi

# the debugger reads these names to say what a waiting thread waits for
if command -v nm >/dev/null; then
  nm "$package/bin/saqut" 2>/dev/null | grep -q rt_channel_receive
  check "the binary keeps its symbol table" $? "no rt_channel_receive"
fi

# the std modules over C libraries
# `https://` needs libssl and libcrypto; nothing listens on port 1, so the answer is the refusal
# of the connection once the libraries are loaded
cat >https.sqt <<'END'
import { httpGet } from "http";

int main() {
    httpGet("https://127.0.0.1:1/") catch e {
        print(e.message);
        return 0;
    };
    return 1;
}
END
out=$(bare "$package/bin/saqut" run https.sqt 2>&1); [[ "$out" != *"cannot load"* && "$out" == *"Connection refused"* ]]; check "https loads OpenSSL: run" $? "$out"

cat >libraries.sqt <<'END'
import { openDatabase, Database } from "sqlite";
import { sha256 } from "openssl";
import { compress, decompress } from "zlib";

int main() {
    let db : Database = openDatabase(":memory:") catch e {
        print(e.message);
        return 1;
    };
    db.close();
    let digest : byte[] = sha256([1, 2, 3]) catch e {
        print(e.message);
        return 1;
    };
    let back : byte[] = decompress(compress(digest), 100) catch e {
        print(e.message);
        return 1;
    };
    print(back.length as string);
    return 0;
}
END
out=$(bare "$package/bin/saqut" run libraries.sqt 2>&1); [ "$out" = 32 ]; check "the std modules over C libraries: run" $? "$out"
# the system's copy, when there is one, is taken before the package's
if command -v strace >/dev/null && ldconfig -p | grep -q 'libsqlite3\.so\.0'; then
  bare "$(command -v strace)" -f -z -qq -s 4096 -e trace=openat -o "$WORK/trace" "$package/bin/saqut" run libraries.sqt >/dev/null 2>&1
  ! grep -q "$package/lib/saqut/ffi/" "$WORK/trace"
  check "the system's libraries come first" $? "$(grep -m3 "$package/lib/saqut/ffi/" "$WORK/trace")"
fi

# directories with spaces and Turkish letters; a symbolic link from a directory on the PATH
mkdir "$WORK/boş luk çığ"
tar -xzf "$archive" -C "$WORK/boş luk çığ"
commands "$(echo "$WORK/boş luk çığ"/saqut-*/bin/saqut)" "a path with spaces and Turkish letters"
mkdir -p "$WORK/home/.local/bin"
ln -s "$package/bin/saqut" "$WORK/home/.local/bin/saqut"
commands "$WORK/home/.local/bin/saqut" "through a symbolic link"
chmod -R a-w "$package"
commands "$package/bin/saqut" "a read-only installation"
chmod -R u+w "$package"

# an incomplete installation says what is missing and does not look elsewhere
for missing in kit/Scrt1.o kit/libgcc_eh.a libsaqutrt.a ld.lld; do
  mv "$package/lib/saqut/$missing" "$WORK/kept"
  rm -f app.elf
  out=$(bare "$package/bin/saqut" build app.sqt -o app.elf 2>&1); code=$?
  [ "$code" = 1 ] && [[ "$out" == *"not found: $package/bin/../lib/saqut/$missing"* || "$out" == *"not found: $package/lib/saqut/$missing"* ]] && [ ! -e app.elf ]
  check "without $missing" $? "$code $out"
  mv "$WORK/kept" "$package/lib/saqut/$missing"
done

mv "$package/lib/saqut/libsaqutrt-lab.a" "$WORK/kept"
out=$(bare "$package/bin/saqut" lab app.sqt 2>&1); code=$?
[ "$code" = 1 ] && [[ "$out" == *"lab runtime library not found: "*"libsaqutrt-lab.a"* ]]
check "without libsaqutrt-lab.a" $? "$code $out"
mv "$WORK/kept" "$package/lib/saqut/libsaqutrt-lab.a"

# which files are read and which programs started
if command -v strace >/dev/null; then
  for command in "run app.sqt" "build app.sqt -o traced.elf" "lab app.sqt -o traced.txt" "bench threads.sqt" "exec 1" "ir app.sqt"; do
    # shellcheck disable=SC2086
    bare "$(command -v strace)" -f -z -qq -s 4096 -e trace=openat,execve -o "$WORK/trace" "$package/bin/saqut" $command >/dev/null 2>&1
    used=$(sed -n 's/.*\(openat([^"]*\|execve(\)"\([^"]*\)".*/\2/p' "$WORK/trace" | sort -u)
    foreign=$(grep -v -e "^$package/" -e "^$WORK/" -e '^/proc/' -e '^/sys/' -e '^/dev/' -e '^/tmp/' \
      -e '^/etc/ld\.so\.' -e '/libc\.so\.6$' -e '/libm\.so\.6$' -e '/ld-linux-x86-64\.so\.2$' \
      -e '^[^/]' -e '^\.' <<<"$used")
    [ -n "$used" ] && [ -z "$foreign" ]; check "saqut $command reads only the package and glibc" $? "$foreign"
  done
else
  echo "package.sh: strace is not installed: the files read are not checked"
fi

# a root with glibc and the package only; `$1` is where this root keeps libc and libm
clean_root() {
  local directory=$1
  shift
  bwrap --unshare-all --die-with-parent --clearenv \
    --ro-bind "$(realpath /lib64/ld-linux-x86-64.so.2)" /lib64/ld-linux-x86-64.so.2 \
    --ro-bind "$libc" "$directory/libc.so.6" --ro-bind "$libm" "$directory/libm.so.6" \
    --setenv LD_LIBRARY_PATH "$directory" --setenv PATH /nonexistent \
    --ro-bind "$package" /opt/saqut --bind "$WORK/programs" /work --chdir /work \
    --proc /proc --dev /dev --tmpfs /tmp "$@"
}
libc=$(ldd /bin/sh | awk '$1 == "libc.so.6" { print $3 }')
libm=$(dirname "$libc")/libm.so.6
if command -v bwrap >/dev/null && clean_root /usr/lib /opt/saqut/bin/saqut --version >/dev/null 2>&1; then
  for directory in /usr/lib /lib64 /lib/x86_64-linux-gnu; do
    rm -f clean.elf
    out=$(clean_root "$directory" /opt/saqut/bin/saqut build threads.sqt -o clean.elf 2>&1 &&
      clean_root "$directory" /work/clean.elf 2>&1); code=$?
    [ "$code" = 0 ] && [ "$out" = 4 ]; check "a clean root with libc in $directory: build and run" $? "$code $out"
  done
  out=$(clean_root /usr/lib /opt/saqut/bin/saqut run app.sqt 2>&1); code=$?
  [ "$code" = 3 ] && [ "$out" = hello ]; check "a clean root: run" $? "$code $out"
  out=$(clean_root /usr/lib /opt/saqut/bin/saqut run https.sqt 2>&1); code=$?
  # this root trusts no certificates: the libraries are loaded and say so
  [ "$code" = 0 ] && [[ "$out" == *"no trusted certificates found"* ]]
  check "a clean root: https with the package's libraries" $? "$code $out"
  # libssl and libcrypto both come from the package, never one of them from elsewhere
  out=$(clean_root /usr/lib --setenv LD_DEBUG libs /opt/saqut/bin/saqut run https.sqt 2>&1)
  used=$(grep -o 'calling init: [^ ]*lib\(ssl\|crypto\)\.so[^ ]*' <<<"$out" | awk '{ print $3 }' | sort -u)
  [ "$(grep -c '^/opt/saqut/' <<<"$used")" = 2 ] && [ "$(wc -l <<<"$used")" = 2 ]
  check "a clean root: one OpenSSL, the package's" $? "$used"
  out=$(clean_root /usr/lib /opt/saqut/bin/saqut run libraries.sqt 2>&1); code=$?
  [ "$code" = 0 ] && [ "$out" = 32 ]; check "a clean root: the std modules with the package's libraries" $? "$code $out"
else
  echo "package.sh: bwrap cannot be used: no clean root check"
fi

if [ "$failures" = 0 ]; then echo "package tests: $checks checks passed"; else echo "package tests: $failures of $checks failed"; fi
exit $((failures != 0))
