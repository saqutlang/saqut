#!/bin/bash
# The ready bindings in examples/ffi (zlib, OpenSSL digests, SQLite): each test program under
# `run` and as a built executable, and the usage programs beside the modules. A module whose C
# library is not installed is skipped by name; 77 when all of them are.
# usage: tests/ffi_examples.sh <path-to-saqut>
SAQUT=$(realpath "${1:-build/saqut}")
TESTS=$(cd "$(dirname "$0")" && pwd)
EXAMPLES=$TESTS/../examples/ffi
export ASAN_OPTIONS=verify_asan_link_order=0
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] ffi-examples: $1: $3"; failures=$((failures + 1)); fi
}
capture() {
  timeout 60 "$@" >"$WORK/.out" 2>"$WORK/.err" </dev/null
  code=$?
  out=$(cat "$WORK/.out")
  err=$(cat "$WORK/.err")
}
available() { # library, a function of it
  printf 'extern "%s" { void %s(); }\nint main() { return 0; }\n' "$1" "$2" >"$WORK/probe.sqt"
  "$SAQUT" run "$WORK/probe.sqt" >/dev/null 2>&1
}
# a finished test program prints only `done`, and `SUM` lines
passed() { # name
  [ "$code" = 0 ] && [ "$(grep -v '^SUM ' <<<"$out")" = done ]
  check "$1" $? "exit $code, $(grep -v '^SUM ' <<<"$out" | head -20) $err"
}

prepare_zlib() {
  printf 'made by gzip\nTürkçe 🚀\n' >theirs.txt
  gzip -kf theirs.txt
}
after_zlib() { # mode
  local file
  for file in big ours empty panic; do
    gzip -t "$file.gz" 2>/dev/null
    check "$1 zlib: gzip accepts $file.gz" $? "gzip -t failed"
  done
}
prepare_openssl() { :; }
reference() { # algorithm, file
  case $1 in
    sha256) sha256sum <"$2" ;;
    sha512) sha512sum <"$2" ;;
    md5) md5sum <"$2" ;;
    sha3-256) openssl dgst -r -sha3-256 <"$2" ;;
    hmac) openssl dgst -r -sha256 -hmac key <"$2" ;;
  esac | cut -d' ' -f1
}
after_openssl() { # mode
  local tag algorithm name sum compared=0
  while read -r tag algorithm name sum; do
    [ "$tag" = SUM ] || continue
    case $algorithm in sha3-256 | hmac) command -v openssl >/dev/null || continue ;; esac
    compared=$((compared + 1))
    [ "$(reference "$algorithm" "$name.bin")" = "$sum" ]
    check "$1 openssl: $algorithm of $name" $? "$sum"
  done <<<"$out"
  [ "$compared" -ge 12 ]
  check "$1 openssl: digests were compared" $? "$compared"
}
prepare_sqlite() {
  rm -f shared.db "veri ü 🚀.db"
  printf 'this is certainly not a database file, only text that is long enough\n%.0s' 1 2 3 4 \
    >garbage.db
}
after_sqlite() { # mode
  command -v sqlite3 >/dev/null || return 0
  local got
  got=$(sqlite3 "veri ü 🚀.db" 'select s, hex(b), d, typeof(s), typeof(b) from t')
  [ "$got" = "Merhaba 🌍|00ABFF|1.5|text|blob" ]
  check "$1 sqlite: the sqlite3 command reads the file" $? "$got"
}

skipped=0
for module in zlib openssl sqlite; do
  case $module in
    zlib) available libz.so.1 zlibVersion ;;
    openssl) available libcrypto.so.3 ERR_clear_error || available libcrypto.so.4 ERR_clear_error ;;
    sqlite) available libsqlite3.so.0 sqlite3_libversion ;;
  esac
  if [ $? != 0 ]; then
    echo "  ffi-examples: $module skipped (library not found)"
    skipped=$((skipped + 1))
    continue
  fi
  # the test program imports the module as <module>_module.sqt
  mkdir "$WORK/$module"
  cp "$EXAMPLES/$module.sqt" "$EXAMPLES/${module}_demo.sqt" "$WORK/$module"
  cp "$EXAMPLES/$module.sqt" "$WORK/$module/${module}_module.sqt"
  cp "$TESTS/ffi_examples/$module.sqt" "$WORK/$module/${module}_test.sqt"
  [ $module = openssl ] && cp "$TESTS/ffi_examples/openssl_error.sqt" "$WORK/$module"
  cd "$WORK/$module" || exit 1

  for mode in run built; do
    prepare_$module
    if [ $mode = run ]; then
      capture "$SAQUT" run "${module}_test.sqt"
    else
      capture "$SAQUT" build "${module}_test.sqt" -o test_program
      [ "$code" = 0 ]
      check "build $module" $? "$err"
      prepare_$module
      capture ./test_program
    fi
    passed "$mode $module"
    after_$module $mode
  done

  capture "$SAQUT" run "${module}_demo.sqt"
  demo=$out
  [ "$code" = 0 ] && [ -n "$demo" ]
  check "run ${module}_demo" $? "exit $code, $err"
  capture "$SAQUT" build "${module}_demo.sqt" -o demo_program
  capture ./demo_program
  # the OpenSSL demo draws no secrets into its output, so all demos print the same twice
  [ "$code" = 0 ] && [ "$out" = "$demo" ]
  check "built ${module}_demo" $? "exit $code, stdout: $out, stderr: $err"

  if [ $module = openssl ]; then
    printf '%s\n' 'openssl_conf = init' '[init]' 'alg_section = algorithms' '[algorithms]' \
      'default_properties = fips=yes' >fips.cnf
    OPENSSL_CONF=$PWD/fips.cnf capture "$SAQUT" run openssl_error.sqt
    [ "$code" = 0 ] && [[ "$out" == "EVP_DigestInit_ex: error:"*"true"*"HMAC: error:"*"done" ]]
    check "openssl: the error queue becomes an Error" $? "exit $code, stdout: $out, $err"
  fi
done

[ $skipped = 3 ] && exit 77
echo "ffi-examples: $((checks - failures))/$checks checks passed"
[ "$failures" = 0 ]
