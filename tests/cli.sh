#!/bin/bash
# The command line: `saqut [command] [file] [flags] [-- program arguments]`: every command, error
# path and exit code.   usage: tests/cli.sh <path-to-saqut>
SAQUT=$(realpath "${1:-build/saqut}")
export ASAN_OPTIONS=verify_asan_link_order=0
WORK=$(mktemp -d)
trap 'chmod -R u+w "$WORK"; rm -rf "$WORK"' EXIT
TESTS=$(cd "$(dirname "$0")" && pwd)
cd "$WORK" || exit 1
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] cli: $1: $3"; failures=$((failures + 1)); fi
}
# runs the arguments: $code, $out and $err
run() {
  "$SAQUT" "$@" >"$WORK/.out" 2>"$WORK/.err" </dev/null
  code=$?
  out=$(cat "$WORK/.out")
  err=$(cat "$WORK/.err")
}
expect() { # name, exit code, text of stderr
  [ "$code" = "$2" ] && [[ "$err" == *"$3"* ]]
  check "$1" $? "exit $code, stderr: $err"
}
nothing_built() { # name
  [ -z "$(find "$WORK" -name '.saqut-build-*')" ]
  check "$1: no build directory is left" $? "$(find "$WORK" -name '.saqut-build-*')"
}

printf 'int main() { print("hello"); return 3; }\n' > app.sqt
printf 'import { args } from "sys";\nint main() { for (const a : string in args()) { print("<" + a + ">"); } return 0; }\n' > args.sqt
printf 'int main() {\n    let a;\n    return 0;\n}\n' > bad.sqt
printf 'export int f() { return "x"; }\n' > broken_lib.sqt
printf 'import { f } from "broken_lib.sqt";\nint main() { return f(); }\n' > uses_broken.sqt
printf 'export int seven() { return 7; }\n' > lib.sqt
printf 'import { seven } from "lib.sqt";\nint main() { return seven(); }\n' > uses_lib.sqt
printf 'int helper() { return 1; }\n' > nomain.sqt
: > empty.sqt

# help and version
run --help; expect "--help" 0 ""; help_text=$out
for command in run build check ir bench fmt exec docs lsp dap help; do
  [[ "$help_text" == *$'\n  '"$command "* ]]; check "help lists the command $command" $? "$help_text"
done
for word in -o --live --fn --asm -O0 --debug --version ' -- '; do
  [[ "$help_text" == *"$word"* ]]; check "help names $word" $? "$help_text"
done
for word in .hir .lir lower --dump --cycles --no-rc-opt --time --preempt DECISIONS; do
  [[ "$help_text" != *"$word"* ]]; check "help does not name $word" $? "$help_text"
done
run help; [ "$code" = 0 ] && [ "$out" = "$help_text" ]; check "help command" $? "$code $out"
run -h; [ "$code" = 0 ] && [ "$out" = "$help_text" ]; check "-h" $? "$code $out"
run; [ "$code" = 2 ] && [ "$out" = "$help_text" ]; check "no command" $? "$code $out"
run help dev; expect "help dev" 0 ""
for word in .hir .lir fmt lower --dump-hir --dump-lir --cycles --no-rc-opt --time --preempt; do
  [[ "$out" == *"$word"* ]]; check "developer help names $word" $? "$out"
done
run help nothing; expect "unknown help topic" 2 "saqut help dev"
# the version is the one CMakeLists.txt names, letter by letter
lists="$TESTS/../CMakeLists.txt"
number=$(sed -nE 's/^project\(.*VERSION ([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' "$lists")
suffix=$(sed -nE 's/.*SAQUT_VERSION="\$\{PROJECT_VERSION\}([^"]*)".*/\1/p' "$lists")
run --version; [ "$code" = 0 ] && [ -n "$number" ] && [ "$out" = "saqut $number$suffix" ]; check "--version" $? "$code $out"

# run
run run app.sqt; [ "$code" = 3 ] && [ "$out" = hello ]; check "run" $? "$code $out $err"
run app.sqt; [ "$code" = 3 ] && [ "$out" = hello ]; check "shorthand" $? "$code $out $err"
run run app.sqt -O0; [ "$code" = 3 ]; check "run with flags" $? "$code $err"
run run args.sqt -- -- -o x --help --version; [ "$out" = $'<-->\n<-o>\n<x>\n<--help>\n<--version>' ]; check "after the first -- everything is the program's" $? "$code $out $err"
run run args.sqt extra; expect "an argument without --" 2 "saqut run <file.sqt> -- extra"
run args.sqt extra; expect "an argument without -- (shorthand)" 2 "-- extra"
run run app.sqt --frobnicate; expect "unknown flag" 2 "unknown option --frobnicate (usage: saqut [command] [file] [flags]"
run frobnicate; expect "unknown command" 2 "unknown command 'frobnicate' (run, build, check, ir, bench, fmt, exec, docs"
run frobnicate app.sqt; expect "unknown command with a file" 2 "unknown command 'frobnicate'"
run run; expect "run without a file" 2 "saqut run <file.sqt>"
run run missing.sqt; expect "run a missing file" 2 "cannot open file 'missing.sqt'"
mkdir dir.sqt plain
run run dir.sqt; expect "run a directory.sqt" 2 "it is a directory"
run run plain; expect "run a directory" 2 "it is a directory"
run run empty.sqt; expect "run an empty file" 1 "no main function"
# a mistake says what was probably meant
run biuld; expect "a typed command" 2 "saqut: unknown command 'biuld'. Did you mean \`build\`? (saqut help lists the commands)"
run chek app.sqt; expect "a typed command with a file" 2 "Did you mean \`check\`?"
run version; expect "version" 2 "Did you mean \`saqut --version\`?"
run app; expect "a file named without .sqt" 2 "saqut: unknown command 'app'. To run the file: saqut app.sqt"
for command in run build check fmt lab; do
  run help $command; expect "help $command" 2 "saqut: there is no help page for '$command'; see \`saqut docs cli\`"
done
mkdir project; cp app.sqt project/main.sqt
run check project; expect "check a folder with a main.sqt" 2 "check needs a file: saqut check project/main.sqt"
run check project/; expect "check a folder with a slash" 2 "saqut check project/main.sqt"
for command in fmt lint; do
  run $command; expect "$command without a file" 2 "saqut: $command needs a file or a folder: saqut $command <file.sqt|folder>"
done
cp app.sqt keep.sqt
for command in build lab; do
  run $command app.sqt -o keep.sqt; expect "$command -o a source file" 2 "keep.sqt': it looks like a source file"
done
cmp -s app.sqt keep.sqt; check "-o left the source file alone" $? ""
run build app.sqt -o new.sqt; expect "-o a new .sqt name" 2 "it looks like a source file"
[ ! -e new.sqt ]; check "-o a new .sqt name writes nothing" $? ""

# only `.lir` goes to the LightIR reader; a missing file says why, as for `.sqt`
cp app.sqt hi; cp app.sqt notes.txt
for command in run fmt; do
  run $command hi; expect "$command a file without .sqt" 2 "saqut: 'hi' is not a .sqt file (rename it to hi.sqt)"
  run $command notes.txt; expect "$command a .txt file" 2 "rename it to notes.sqt"
  for missing in yok yok.lir yok.hir ""; do
    run $command "$missing"; expect "$command missing '$missing'" 2 "saqut: cannot open file '$missing': No such file or directory"
  done
done
cmp -s app.sqt hi; check "a refused fmt leaves the file alone" $? ""
run run app.sqt -o x; expect "-o with run" 2 "-o belongs to build"

# check
run check app.sqt; [ "$code" = 0 ] && [ -z "$out$err" ]; check "check a good program is silent" $? "$code $out $err"
for program in bad uses_broken; do
  run run "$program.sqt"; wanted=$err
  run check "$program.sqt"
  [ "$code" = 1 ] && [ -z "$out" ] && [ -n "$err" ] && [ "$err" = "$wanted" ]; check "check $program: the text of run" $? "$code [$err] run: [$wanted]"
done
# a flag may stand before the command or the file; what follows `--` is still the program's
for flags in "-O0" "--debug" "--time"; do
  run $flags app.sqt; [ "$code" = 3 ] && [ "$out" = hello ]; check "$flags before the file" $? "$code $out $err"
  run $flags run app.sqt; [ "$code" = 3 ] && [ "$out" = hello ]; check "$flags before run" $? "$code $out $err"
  run $flags; expect "$flags alone" 2 "saqut: $flags needs a file: saqut run <file.sqt> $flags"
done
run -O0 check app.sqt; [ "$code" = 0 ] && [ -z "$out$err" ]; check "-O0 before check" $? "$code $err"
run -O0 exec '1 + 1'; [ "$code" = 0 ] && [ "$out" = 2 ]; check "-O0 before exec" $? "$code $out $err"
run -O0 build app.sqt -o early.elf; [ "$code" = 0 ] && [ -x early.elf ]; check "-O0 before build" $? "$code $err"
run -O0 args.sqt -- -O3 run; [ "$code" = 0 ] && [ "$out" = $'<-O3>\n<run>' ]; check "a flag first, then \`--\`" $? "$code $out $err"
run -O0 app.sqt extra; expect "a flag first, then an extra argument" 2 "extra argument 'extra'"

# `--debug` adds checks, not output: the compiler's own counts stay with its tests
printf 'class P { public x : int; P() { this.x = 1; } }\nint main() { let p : P = new P(); print("hi"); return p.x - 1; }\n' > debug.sqt
for command in "run debug.sqt" "debug.sqt"; do
  # shellcheck disable=SC2086
  run $command --debug; [ "$code" = 0 ] && [ "$out" = hi ] && [ -z "$err" ]; check "$command --debug prints only the program's output" $? "$code $out $err"
done
run exec 'print("hi");' --debug; [ "$code" = 0 ] && [ "$out" = hi ] && [ -z "$err" ]; check "exec --debug prints only the program's output" $? "$code $out $err"
run check uses_broken.sqt; expect "an error in an imported file names it" 1 "broken_lib.sqt:1:"
# `check` needs no `main`; `run`, `build`, `ir` and `exec` still do
for program in nomain empty; do
  run check $program.sqt; [ "$code" = 0 ] && [ -z "$out$err" ]; check "check $program is silent" $? "$code $out $err"
  run run $program.sqt; expect "run $program" 1 "no main function"
  run build $program.sqt -o $program.elf; expect "build $program" 1 "no main function"
  run ir $program.sqt; expect "ir $program" 1 "no main function"
done
printf 'export int f() { return "x"; }\n' > nomain_bad.sqt
run check nomain_bad.sqt; expect "a module with an error" 1 "nomain_bad.sqt:1:"
[ "$(grep -c 'error: ' .err)" = 1 ] && ! grep -q 'no main' .err; check "only that error" $? "$err"
printf 'export int ok() { return 1; }\nint never() { return true; }\n' > never_called.sqt
run check never_called.sqt; expect "an error in a function nobody calls" 1 "never_called.sqt:2:"
printf 'import { two } from "chain_b.sqt";\nint main() { return 3 + "k"; }\n' > chain_a.sqt
printf 'import { deep } from "chain_c.sqt";\nexport int two() { return "x"; }\n' > chain_b.sqt
printf 'export int deep() { let x : int = "a"; return 1; }\n' > chain_c.sqt
run check chain_a.sqt; [ "$code" = 1 ] && grep -q chain_a.sqt:2: .err && grep -q chain_b.sqt:2: .err && grep -q chain_c.sqt:1: .err
check "errors of a chain of three files" $? "$code $err"
# the two libraries have the same text: their warnings stand at the same position
printf 'Result<void> r() { return; }\nexport void one() { r(); }\n' > same_one.sqt
printf 'Result<void> r() { return; }\nexport void two() { r(); }\n' > same_two.sqt
printf 'import { one } from "same_one.sqt";\nexport void via() { one(); }\n' > via.sqt
printf 'import { one } from "same_one.sqt";\nimport { two } from "same_two.sqt";\nimport { via } from "via.sqt";\nint main() { one(); two(); via(); return 0; }\n' > twice_imported.sqt
run check twice_imported.sqt
[ "$code" = 0 ] && [ -z "$out" ] && [ "$(grep -c 'warning: ' .err)" = 2 ] && [ "$(grep -c '^same_one.sqt:2:' .err)" = 1 ] && [ "$(grep -c '^same_two.sqt:2:' .err)" = 1 ]
check "each warning of an imported file, once" $? "$code $err"
printf 'import { b } from "ring_b.sqt";\nResult<void> r() { return; }\nexport void a() { r(); b(); }\n' > ring_a.sqt
printf 'import { a } from "ring_a.sqt";\nResult<void> r() { return; }\nexport void b() { r(); a(); }\n' > ring_b.sqt
run check ring_a.sqt; [ "$code" = 0 ] && [ "$(grep -c 'warning: ' .err)" = 2 ]; check "imports in a circle" $? "$code $err"
printf 'extern "libz.so.1" {\n    c_ulong compressBound(n : c_ulong);\n}\n' > only_extern.sqt
run check only_extern.sqt; [ "$code" = 0 ] && [ -z "$out$err" ]; check "an extern file alone" $? "$code $err"
printf 'export T first<T>(a : T[]) { return a[0]; }\nexport class Box<T> { public v : T; Box(v : T) { this.v = v; } }\n' > only_generic.sqt
run check only_generic.sqt; [ "$code" = 0 ] && [ -z "$out$err" ]; check "a module of generics" $? "$code $err"
printf 'int main(n : int) { return n; }\n' > badmain.sqt
run check badmain.sqt; expect "a main of the wrong shape" 1 "main must be"
run check missing.sqt; expect "check a missing file" 2 "cannot open file 'missing.sqt'"
run check plain; expect "check a directory" 2 "it is a directory"
run check; expect "check without a file" 2 "saqut check <file.sqt>"
run check app.sqt -o x; expect "check with -o" 2 "-o belongs to build"
run check app.sqt -- a; expect "check with program arguments" 2 "arguments after"
run check app.sqt lib.sqt; expect "check two files" 2 "extra argument 'lib.sqt'"
run check x.hir; expect "check a .hir file" 2 "check needs a .sqt file"
printf 'int main() { print("never"); return 1; }\n' > never.sqt
run check never.sqt; [ "$code" = 0 ] && [ -z "$out" ]; check "check does not run the program" $? "$code $out"
"$SAQUT" check app.sqt >&-; code=$?; [ "$code" = 0 ]; check "check with stdout closed" $? "$code"

# a `Result` where its value is needed: `as` cannot open it, the hint names what does, and every
# form it names compiles
result_case() { # name, return type of f, body with USE for the expression, hint part
  printf 'int take(v : int) { return v; }\n%s f() {\n    %s\n}\nint main() { return 0; }\n' "$2" "${3//USE/int.parse(\"1\")}" > r.sqt
  run check r.sqt; [ "$code" = 1 ] && [[ "$err" == *"hint: "*"$4"* && "$err" != *'with `as`'* && "$err" != *'explicitly with `as`'* ]]
  check "Result: $1: the hint" $? "$code $err"
}
result_compiles() { # name, return type of f, body
  printf 'int take(v : int) { return v; }\n%s f() {\n    %s\n}\nint main() { return 0; }\n' "$2" "$3" > r.sqt
  run check r.sqt; [ "$code" = 0 ]; check "Result: $1 compiles" $? "$code $err"
}
declare -A uses=(
  [declaration]='let n : int = USE; return N;'
  [assignment]='let n : int = 0; n = USE; return N;'
  [argument]='let n : int = take(USE); return N;'
  [return]='return WRAP;'
  [operator]='let n : int = USE + 1; return N;'
)
for place in declaration assignment argument return operator; do
  body=${uses[$place]}
  body=${body//WRAP/USE}
  plain=${body//N;/n;}
  # in a function that returns no Result, `?` is not offered
  result_case "$place" int "$plain" '(`?` needs a function that returns a Result)'
  [[ "$err" != *'x?`'* ]]; check "Result: $place: no ? without a Result to return" $? "$err"
  if [ $place = return ]; then continue; fi # in a Result function `return x` is no error
  result_case "$place in a Result function" 'Result<int>' "$plain" 'x?`'
  p='int.parse("1")'
  forms=("$p?" "$p ?? 0" "$p catch e { yield 0; }")
  [ $place = operator ] && forms=("$p?" "($p ?? 0)" "($p catch e { yield 0; })")
  for form in "${forms[@]}"; do
    result_compiles "$place: $form" 'Result<int>' "${plain//USE/$form}"
  done
  for form in "${forms[@]:1}"; do
    result_compiles "$place in int: $form" int "${plain//USE/$form}"
  done
done
for form in 'int.parse("1") ?? 0' 'int.parse("1") catch e { yield 0; }'; do
  result_compiles "return in int: $form" int "return $form;"
done

# warnings: an ignored `Result` is shown by `check` and `build`; `run` shows only the program's
# output, panics and errors (K-195)
printf 'Result<void> work() { return; }\nint main() { work(); print("done"); return 3; }\n' > warn.sqt
run check warn.sqt
[ "$code" = 0 ] && [ -z "$out" ] && [[ "$err" == "warn.sqt:2:14: warning: the \`Result<void>\` of this call is ignored"*"[IgnoredResult]"$'\n  hint: '* ]]
check "check warns about an ignored Result and succeeds" $? "$code $out $err"
run check warn.sqt; checked=$err
run run warn.sqt; [ "$code" = 3 ] && [ "$out" = done ] && [ -z "$err" ]; check "run does not warn" $? "$code $out $err"
run warn.sqt; [ "$code" = 3 ] && [ "$out" = done ] && [ -z "$err" ]; check "saqut <file> does not warn" $? "$code $out $err"
run build warn.sqt -o warn.elf; [ "$code" = 0 ] && [ -z "$out" ] && [ "$err" = "$checked" ]; check "build warns like check" $? "$code $out $err"
out=$(./warn.elf 2>.err); code=$?; [ "$code" = 3 ] && [ "$out" = done ] && [ ! -s .err ]; check "the built program does not warn" $? "$code $out $(cat .err)"
run build warn.sqt -o warn.elf --trace; [ "$code" = 0 ] && [ "$(grep -c 'warning: ' .err)" = 1 ]; check "build --trace warns once" $? "$code $err"
run run warn.sqt --debug; [ "$code" = 3 ] && [ "$out" = done ] && [[ "$err" != *warning* ]]; check "run --debug does not warn" $? "$code $out $err"
run ir warn.sqt --fn main; [ "$code" = 0 ] && [[ "$err" != *warning* ]]; check "ir does not warn" $? "$code $err"
"$SAQUT" run warn.sqt >both.txt 2>&1; printf 'int main() { work(); print("x"); let a : int[] = [1,]; return a[5]; }\nResult<void> work() { return; }\n' >warn_panic.sqt
[ "$(cat both.txt)" = done ]; check "run writes the program's output only" $? "$(cat both.txt)"
run run warn_panic.sqt; [ "$code" = 101 ] && [ "$out" = x ] && [[ "$err" == *panic* && "$err" != *warning* ]]; check "run shows the panic without the warning" $? "$code $out $err"
printf 'Result<void> work() { return; }\nvoid twice<T>(v : T) { work(); }\nint main() { twice<int>(1); twice<string>("a"); for (let i : int = 0; i < 3; i += 1) { if (i == 9) { return 1; } work(); } return 0; }\n' >warn_twice.sqt
run build warn_twice.sqt -o warn_twice.elf; [ "$code" = 0 ] && [ "$(grep -c 'warning: ' .err)" = 2 ]; check "each warning is written once" $? "$code $err"
run check warn_twice.sqt; checked=$err; run build warn_twice.sqt -o warn_twice.elf; [ "$err" = "$checked" ]; check "build and check agree on a generic" $? "$err / $checked"
printf 'Result<void> work() { return; }\nvoid unused() { work(); }\nint main() { if (false) { work(); } return 0; }\n' >warn_unused.sqt
run check warn_unused.sqt; checked=$err; run build warn_unused.sqt -o warn_unused.elf; [ "$code" = 0 ] && [ "$(grep -c 'warning: ' .err)" = 2 ] && [ "$err" = "$checked" ]; check "code that never runs warns as in check" $? "$err / $checked"
run run warn_unused.sqt; [ "$code" = 0 ] && [ -z "$err" ]; check "run does not warn about code that never runs" $? "$code $err"
printf 'Result<void> work() { return; }\nint main() { work(); let a : int = "x"; return a; }\n' >warn_error.sqt
for command in run build; do
  if [ $command = build ]; then run build warn_error.sqt -o warn_error.elf; else run run warn_error.sqt; fi
  [ "$code" = 1 ] && [[ "$err" == *"error: cannot initialize"* && "$err" != *IgnoredResult* ]]; check "$command: a failed program shows its errors only" $? "$code $err"
done
run check warn_error.sqt; [ "$code" = 1 ] && [[ "$err" == *IgnoredResult*"error: cannot initialize"* ]]; check "check shows the warning beside the error" $? "$code $err"
run bench warn.sqt; [[ "$err" != *warning* ]]; check "bench does not warn" $? "$code $err"
printf 'int main() { ;; let a : int = "x"; return a; }\n' >parser_warn.sqt
run run parser_warn.sqt; [ "$code" = 1 ] && [[ "$err" == *"error: "* && "$err" != *warning* ]]; check "run: not even a parser warning beside an error" $? "$code $err"
run exec 'Result<void> work() { return; } work();'; [ "$code" = 0 ] && [ -z "$err" ]; check "exec does not warn" $? "$code $err"
printf 'export Result<void> work() { return; }\nexport void inside() { work(); }\n' > warn_lib.sqt
printf 'import { inside } from "warn_lib.sqt";\nint main() { inside(); return 0; }\n' > uses_warn.sqt
run check uses_warn.sqt; [ "$code" = 0 ] && [ -z "$out" ] && [[ "$err" == "warn_lib.sqt:2:"*"warning: "* ]]; check "check shows the warnings of an imported file" $? "$code $err"
for command in run "build -o uses_warn.elf"; do
  run $command uses_warn.sqt; [ "$code" = 0 ] && [ -z "$out$err" ]; check "$command: the warnings of an imported file are not shown" $? "$code $err"
done
printf 'import { Map } from "map";\nimport { parse } from "json";\nint main() { const m : Map<string, int> = new Map<string, int>(); m.set("a", parse("1") catch e { return 1; } == null ? 0 : 1); return 0; }\n' >warn_std.sqt
run run warn_std.sqt; [[ "$err" != *warning* ]]; check "the standard library warns about nothing" $? "$code $err"
run check warn_std.sqt; [[ "$err" != *warning* ]]; check "check: the standard library warns about nothing" $? "$code $err"

# one comma may follow the last element of an array literal and of an enum (K-165)
printf 'enum E {\n    A,\n    B = 5, // last\n}\nint main() {\n    let a : int[] = [\n        1,\n        2, // last\n    ];\n    let b : E = E.B;\n    return a.length + (b as int);\n}\n' >commas.sqt
run run commas.sqt; [ "$code" = 7 ] && [ -z "$out$err" ]; check "trailing commas run" $? "$code $out $err"
printf 'int main() { let a : int[] = [1,,2]; return 0; }\n' >doubled.sqt
run check doubled.sqt; expect "a doubled comma" 1 'doubled.sqt:1:33: error: an array element was expected before `,` [ExpectedExpression]'
[ "$(grep -c ' error: ' .err)" = 1 ]; check "a doubled comma: one error" $? "$err"
printf 'enum E { , }\nint main() { return 0; }\n' >lone.sqt
run check lone.sqt; expect "a lone comma in an enum" 1 'lone.sqt:1:10: error: an enum member name was expected before `,`'
[ "$(grep -c ' error: ' .err)" = 1 ]; check "a lone comma in an enum: one error" $? "$err"

# the hint of a reserved word
printf 'static int count = 0;\nint main() { return 0; }\n' > static.sqt
run check static.sqt; expect "static says what to write instead" 1 "hint: \`static\` marks a member of a class"
printf 'int main() { let copy : int = 1; return copy; }\n' > keyword.sqt
run check keyword.sqt; expect "a keyword as a name says it is reserved" 1 "hint: the word is reserved: choose another name"
printf 'import { Set } from "set";\nint main() { let a : string[] = new Set<string>(); return a.length; }\n' > set_hint.sqt
run check set_hint.sqt; expect "a Set for an array names items()" 1 'hint: take its contents: `items()`'
printf 'import { Map } from "map";\nstring[] f() { return new Map<string, int>(); }\nint main() { return 0; }\n' > map_hint.sqt
run check map_hint.sqt; expect "a Map for an array names keys()" 1 'hint: take its contents: `keys()`, `values()` or `entries()`'
# A class walked with one name is offered `keys()` only when it has a public one without parameters.
walked() { # members of the walked class
    printf 'class Walk {\n    public bool next() { return false; }\n    public int key() { return 1; }\n    public int value() { return 2; }\n}\nclass Box {\n    public Walk iterator() { return new Walk(); }\n    %s\n}\nint main() {\n    for (let x : int in new Box()) { print(x); }\n    return 0;\n}\n' "$1" > walked.sqt
    run check walked.sqt
}
offer='hint: write a name for the key and one for the value'
walked ''; [[ "$err" == *"$offer"* && "$err" != *'keys()'* ]]; check "no keys(): not offered" $? "$err"
walked 'private int[] keys() { return [1]; }'; [[ "$err" == *"$offer"* && "$err" != *'keys()'* ]]; check "private keys(): not offered" $? "$err"
walked 'public int[] keys(n : int) { return [n]; }'; [[ "$err" == *"$offer"* && "$err" != *'keys()'* ]]; check "keys(n): not offered" $? "$err"
walked 'public int[] keys() { return [1]; }'; expect "public keys() is offered" 1 "$offer, or walk \`keys()\`"

# build
run build app.sqt -o app.elf; [ "$code" = 0 ] && [ -z "$out$err" ] && [ -x app.elf ]; check "build" $? "$code $out $err"
out=$(./app.elf); code=$?; [ "$code" = 3 ] && [ "$out" = hello ]; check "the executable" $? "$code $out"
nothing_built "build"
[ ! -e app.elf.o ]; check "no object file next to the output" $? ""
run build -o early.elf app.sqt; expect "-o before the file" 0 ""
run build uses_lib.sqt -o uses.elf -O0 --debug; expect "build with flags" 0 ""
./uses.elf; [ $? = 7 ]; check "imports in the executable" $? ""
run build args.sqt -o args.elf; got=$(./args.elf a -- 'b c'); [ "$got" = $'<a>\n<-->\n<b c>' ]; check "arguments of the executable" $? "$got"
mkdir 'boş luk ç'
cp app.sqt 'boş luk ç/uygulama ığ.sqt'
run build 'boş luk ç/uygulama ığ.sqt' -o 'boş luk ç/çıktı dosyası'; expect "a path with spaces and Turkish letters" 0 ""
out=$('boş luk ç/çıktı dosyası'); [ "$out" = hello ]; check "its executable" $? "$out"
(cd 'boş luk ç' && "$SAQUT" build 'uygulama ığ.sqt' -o here) && [ -x 'boş luk ç/here' ]; check "a bare output name" $? ""

run build app.sqt; expect "build without -o" 2 "saqut build <file.sqt> -o <output>"
[ ! -e app ] && [ ! -e a.out ]; check "build without -o makes no file" $? "$(ls)"
run build app.sqt -o; expect "-o without a value" 2 "-o needs a file name"
run build app.sqt -o -O0; expect "-o followed by a flag" 2 "-o needs a file name"
run build app.sqt -o ''; expect "-o with an empty name" 2 "-o needs a file name"
run build app.sqt -o -- x; expect "-o followed by --" 2 "-o needs a file name"
run build app.sqt -o one -o two; expect "-o twice" 2 "-o is given twice"
[ ! -e one ] && [ ! -e two ]; check "-o twice makes no file" $? ""
run build app.sqt -o x -- a; expect "build with program arguments" 2 "arguments after"
run build app.sqt -- -o x; expect "-o after -- is not the compiler's" 2 "arguments after"
[ ! -e x ]; check "it makes no file" $? ""
run build app.sqt -o x --cycles=off; expect "a runtime switch with build" 2 "--cycles only works with run"
run build -o x; expect "build without a file" 2 "saqut build <file.sqt> -o <output>"
run build missing.sqt -o x; expect "build a missing file" 2 "cannot open file 'missing.sqt'"
run build plain -o x; expect "build a directory" 2 "it is a directory"
run build app.sqt -o plain; expect "the output is a directory" 2 "cannot write 'plain': it is a directory"
run build app.sqt -o no/such/x; expect "the output directory is missing" 2 "its directory does not exist"
run build app.sqt -o app.sqt/x; expect "the output directory is a file" 2 "its directory does not exist"
run build app.sqt -o /dev/null; expect "the output is a device" 2 "not a regular file"
cp app.sqt keep.sqt
run build app.sqt -o app.sqt; expect "the output is the source" 2 "it is a source file"
run build app.sqt -o ./plain/../app.sqt; expect "the output is the source by another name" 2 "it is a source file"
ln -s app.sqt link_to_app
run build app.sqt -o link_to_app; expect "the output is a link to the source" 2 "it is a source file"
cmp -s app.sqt keep.sqt; check "the source is untouched" $? ""
run build uses_lib.sqt -o lib.sqt; expect "the output is an imported file" 2 "it is a source file"
grep -q seven lib.sqt; check "the imported file is untouched" $? ""
run build empty.sqt -o x; expect "build an empty file" 1 "no main function"
run build nomain.sqt -o x; expect "build without main" 1 "no main function"
[ ! -e x ]; check "a failed build makes no file" $? ""
echo previous > old.elf
for program in bad uses_broken nomain; do
  run build "$program.sqt" -o old.elf; expect "build $program" 1 "error:"
  [ "$(cat old.elf)" = previous ]; check "build $program keeps the old output" $? "$(head -c 40 old.elf)"
done
# the linker fails after the object file is made
PATH=/nonexistent "$SAQUT" build app.sqt -o nopath.elf 2>.err; code=$?; err=$(cat .err)
if grep -qa -e __asan_init -e __tsan_init "$SAQUT"; then
  # a sanitizer build links with c++
  expect "no C++ compiler" 1 'cannot run `c++`'
  [ ! -e nopath.elf ]; check "no C++ compiler: no output" $? ""
  printf '#!/bin/sh\nwhile [ "$1" != -o ]; do shift; done\necho half > "$2"\nexit 1\n' > plain/c++; chmod +x plain/c++
  PATH=$WORK/plain "$SAQUT" build app.sqt -o old.elf 2>.err; code=$?; err=$(cat .err)
  expect "a failing linker" 1 "linking failed"
  [ "$(cat old.elf)" = previous ]; check "a half written link does not reach the output" $? "$(cat old.elf)"
  PATH=$WORK/plain "$SAQUT" build app.sqt -o fresh.elf 2>/dev/null; [ ! -e fresh.elf ]; check "a failing linker leaves no output" $? ""
else
  # no compiler and no linker of the system is needed
  [ "$code" = 0 ] && [ -z "$err" ] && ./nopath.elf >/dev/null; [ $? = 3 ]; check "build with an empty PATH" $? "$code $err"
  # an installation of our own: <prefix>/bin/saqut beside <prefix>/lib/saqut
  here=$(dirname "$SAQUT"); files=$here/../lib/saqut
  [ -d "$files" ] || files=$here
  mkdir -p fake/bin fake/lib/saqut
  cp "$SAQUT" fake/bin/saqut
  cp -r "$files/kit" "$files/libsaqutrt.a" fake/lib/saqut/
  cat > fake/lib/saqut/ld.lld <<'LINKER'
#!/bin/sh
echo "LD_LIBRARY_PATH=$LD_LIBRARY_PATH" >&2
while [ "$1" != -o ]; do shift; done
echo half > "$2"
exit 1
LINKER
  chmod +x fake/lib/saqut/ld.lld
  # an installed package brings its libraries; a build tree finds its LLVM by itself
  [ "$files" = "$here" ] || cp "$files"/*.so* fake/lib/saqut/
  installed() { "$WORK/fake/bin/saqut" build app.sqt -o "$1" 2>.err; code=$?; err=$(cat .err); }
  installed old.elf; expect "a failing linker of the installation" 1 "linking failed"
  [[ "$err" == *"LD_LIBRARY_PATH=$WORK/fake/lib/saqut"$'\n'* ]]; check "the linker gets the libraries of the installation" $? "$err"
  LD_LIBRARY_PATH=/mine "$WORK/fake/bin/saqut" build app.sqt -o old.elf 2>.err; err=$(cat .err)
  [[ "$err" == *"LD_LIBRARY_PATH=$WORK/fake/lib/saqut:/mine"* ]]; check "the user's library path is kept behind it" $? "$err"
  [ "$(cat old.elf)" = previous ]; check "a half written link does not reach the output" $? "$(cat old.elf)"
  installed fresh.elf; [ ! -e fresh.elf ]; check "a failing linker leaves no output" $? ""
  ln -s "$WORK/fake/bin/saqut" linked-saqut
  ./linked-saqut build app.sqt -o old.elf 2>.err; code=$?; err=$(cat .err)
  expect "a link to the binary uses its installation" 1 "linking failed"
  for missing in kit/crtn.o kit/libstdc++.a libsaqutrt.a ld.lld; do
    mv "fake/lib/saqut/$missing" kept
    installed old.elf; expect "without $missing" 1 "not found: $WORK/fake/lib/saqut/$missing (the installation of saqut is incomplete)"
    mv kept "fake/lib/saqut/$missing"
  done
  [ "$(cat old.elf)" = previous ]; check "a failed link keeps the old output" $? ""
fi
nothing_built "failed builds"
run build app.sqt -o old.elf; expect "an existing output is replaced" 0 ""
./old.elf >/dev/null; [ $? = 3 ]; check "the replaced output runs" $? ""
mkdir readonly; echo previous > readonly/old; chmod 555 readonly
if [ "$(id -u)" != 0 ]; then
  run build app.sqt -o readonly/new; expect "a read-only directory" 2 "cannot write 'readonly/new': "
  run build app.sqt -o readonly/old; expect "an output in a read-only directory" 2 "cannot write 'readonly/old': "
  [ "$(cat readonly/old)" = previous ]; check "it is kept" $? ""
fi
chmod 755 readonly
"$SAQUT" build app.sqt -o closed.elf >&- 2>.err; code=$?; [ "$code" = 0 ] && ./closed.elf >/dev/null; [ $? = 3 ]; check "build with stdout closed" $? "$code $(cat .err)"
"$SAQUT" build app.sqt -o noin.elf <&- ; code=$?; [ "$code" = 0 ] && [ -x noin.elf ]; check "build with stdin closed" $? "$code"

# a recursion overflows at the same depth in the executable as under run
printf 'int f(n : int) { let s : string = n as string; print(s); let r : int = f(n + 1); return r + s.length; }\nint main() { return f(1); }\n' > deep.sqt
run run deep.sqt; under_run=$(wc -l < .out)
run build deep.sqt -o deep.elf; ./deep.elf > .deep 2>/dev/null; code=$?; built=$(wc -l < .deep)
# a sanitizer build instruments the code of `run` only, so its frames are of another size
if grep -qa -e __asan_init -e __tsan_init -e __ubsan_handle "$SAQUT"; then under_run=$built; fi
[ "$code" = 101 ] && [ "$under_run" = "$built" ]; check "stack overflow at the same depth" $? "run $under_run, executable $built, exit $code"

# a stack overflow names no place rather than a made-up one: `main` and a thread, both levels
cat > over.sqt <<'SQT'
int f(n : int, a : int[]) {
    let b : int[] = [n];
    return f(n + 1, b) * 3 + b[0] + a.length;
}
void deep() { print(f(1, [])); }
int main() {
    deep();
    return 0;
}
SQT
sed 's/^    deep();$/    spawn deep();/' over.sqt > spawned.sqt
for level in -O0 -O3; do
  for case in "over 101 panic: stack overflow" "spawned 0 panic: stack overflow (thread spawned at spawned.sqt:7:5)"; do
    read -r name wanted line <<< "$case"
    run run $level $name.sqt; [ "$code" = "$wanted" ] && [ "$(cat .err)" = "$line" ]
    check "overflow line of $name, run $level" $? "$code $(cat .err)"
    run build $level $name.sqt -o $name.elf; ./$name.elf >/dev/null 2>.over; code=$?
    [ "$code" = "$wanted" ] && [ "$(cat .over)" = "$line" ]
    check "overflow line of $name, build $level" $? "$code $(cat .over)"
  done
done

# ir
cat > ir.sqt <<'SQT'
import { seven } from "lib.sqt";
class Dog { public name : string; Dog(n : string) { this.name = n; } public string speak() { return this.name + " woof"; } }
T first<T>(a : T[]) { return a[0]; }
T never<T>(a : T) { return a; }
int add(a : int) { return a + 1; }
int add(a : int, b : int) { return a + b; }
int apply(x : int, f : int(int)) { return f(x); }
int main() {
    print("ran");
    let d : Dog = new Dog("rex");
    print(d.speak());
    print(first([1, 2]) as string);
    print(first(["x"]));
    print((apply(seven(), int(x : int) { return add(x); }) + add(1, 2)) as string);
    return 0;
}
SQT
defines() { grep '^define' .out | LC_ALL=C sed 's/.*@\([A-Za-z0-9_.]*\)(.*/\1/' | sort | tr '\n' ' '; }
run ir ir.sqt; [ "$code" = 0 ]; check "ir" $? "$code $err"
listed=$(defines)
for name in sqt.main sqt.add sqt.add.1 sqt.Dog.speak sqt.apply; do
  [[ " $listed" == *" $name "* ]]; check "ir lists $name" $? "$listed"
done
[[ "$listed" != *seven* && ! "$listed" =~ sqt\.m[0-9] ]]; check "ir lists only the given file" $? "$listed"
[[ "$out" != *$'\nran'* ]]; check "ir runs nothing" $? "$out"
run ir ir.sqt --fn add; [ "$(defines)" = "sqt.add sqt.add.1 " ]; check "ir --fn: every overload" $? "$(defines) $err"
run ir ir.sqt --fn first; [ "$(grep -c '^define' .out)" = 2 ]; check "ir --fn: every generic copy" $? "$(defines) $err"
run ir ir.sqt --fn 'first<int>'; [ "$(grep -c '^define' .out)" = 1 ]; check "ir --fn: one generic copy" $? "$(defines) $err"
run ir ir.sqt --fn Dog.speak; [ "$(defines)" = "sqt.Dog.speak " ]; check "ir --fn: a method" $? "$(defines) $err"
run ir ir.sqt --fn seven; [[ "$(defines)" == *seven* ]]; check "ir --fn: an imported function" $? "$(defines) $err"
run ir ir.sqt --fn main; [ "$(defines)" = "sqt.main " ]; check "ir --fn main" $? "$(defines) $err"
run ir ir.sqt --fn add -O0; [[ "$out" == *alloca* || "$out" == *'movq %rsp'* ]] && [ "$(defines)" = "sqt.add sqt.add.1 " ]; check "ir -O0" $? "$out $err"
run ir ir.sqt --fn add --asm; [ "$code" = 0 ] && [[ "$out" == *$'sqt.add:\n'* && "$out" == *$'sqt.add.1:\n'* && "$out" != *define* && "$out" != *sqt.main* ]]; check "ir --fn --asm" $? "$out $err"
run ir ir.sqt --asm; [[ "$out" == *$'sqt.main:\n'* && "$out" != *$'sqt.m3.seven:\n'* ]]; check "ir --asm" $? "$out $err"
run ir ir.sqt --fn spek; expect "ir: unknown function" 1 "similar names: Dog.speak"
[ -z "$out" ]; check "ir: unknown function prints no code" $? "$out"
run ir ir.sqt --fn zzzzzz; expect "ir: nothing similar" 1 "no function 'zzzzzz'"
run ir ir.sqt --fn never; expect "ir: a generic function never called" 1 "only for the types it is called with"
run ir bad.sqt; expect "ir: compile error" 1 "bad.sqt:2:9: error:"
run ir missing.sqt; expect "ir: missing file" 2 "cannot open file"
run ir; expect "ir without a file" 2 "saqut ir <file.sqt>"
run ir x.hir; expect "ir of a .hir file" 2 "needs a .sqt file"
run ir ir.sqt --fn; expect "--fn without a name" 2 "--fn needs a function name"
run ir ir.sqt --fn --asm; expect "--fn followed by a flag" 2 "--fn needs a function name"
run ir ir.sqt --fn add --fn main; expect "--fn twice" 2 "--fn is given twice"
run run ir.sqt --fn add; expect "--fn with run" 2 "belong to ir"
run build app.sqt -o x --asm; expect "--asm with build" 2 "belong to ir"
run ir ir.sqt -o x; expect "ir with -o" 2 "-o belongs to build"
run ir ir.sqt -- a; expect "ir with program arguments" 2 "arguments after"

# bench
printf 'import { args } from "sys";\nimport { readLine } from "stdin";\nint main() { print("NOISE"); print(args().length as string); let line : opt<string> = readLine() catch e { return 8; }; if (line != null) { return 9; } return 0; }\n' > quiet.sqt
"$SAQUT" bench quiet.sqt >.out 2>.err <<< "typed"; code=$?; out=$(cat .out); err=$(cat .err)
[ "$code" = 0 ] && [ -z "$err" ]; check "bench: stdin is empty" $? "$code $err"
[[ "$out" == "quiet.sqt: 10 runs at -O3"* && "$out" != *NOISE* ]]; check "bench hides what the program prints" $? "$out"
pattern=$'\n  min +[0-9.]+ (us|ms|s)\n  median +[0-9.]+ (us|ms|s)\n  max +[0-9.]+ (us|ms|s)$'
[[ "$out" =~ $pattern ]]; check "bench: three times" $? "$out"
# every run is its own process: ten lines appended
printf 'import { appendFile } from "fs";\nimport { args } from "sys";\nimport { encode } from "utf8";\nint main() { appendFile(args()[0], encode(args()[1] + "\\n")) catch e { return 1; }; return 0; }\n' > count.sqt
run bench count.sqt -O1 -- runs.txt '-- -o'; [ "$code" = 0 ] && [ "$(wc -l < runs.txt)" = 10 ] && [ "$(head -1 runs.txt)" = "-- -o" ] && [[ "$out" == *"at -O1"* ]]; check "bench: ten runs, the program's arguments" $? "$code $out $err"
printf 'int main() { print("before"); let z : int = 0; return 1 / z; }\n' > crash.sqt
run bench crash.sqt; expect "bench: a panic" 101 "panic: division by zero"
[[ "$err" == *"nothing is measured"* && -z "$out" ]]; check "bench: no times after a panic" $? "$out $err"
run bench app.sqt; expect "bench: a failing exit code" 3 "exit code 3; nothing is measured"
run bench bad.sqt; expect "bench: compile error" 1 "bad.sqt:2:9: error:"
run bench missing.sqt; expect "bench: missing file" 2 "cannot open file"
run bench; expect "bench without a file" 2 "saqut bench <file.sqt>"
run bench x.lir; expect "bench of a .lir file" 2 "needs a .sqt file"
run bench quiet.sqt -o x; expect "bench with -o" 2 "-o belongs to build"
run bench quiet.sqt extra; expect "bench: an argument without --" 2 "extra argument 'extra'"
run bench quiet.sqt --cycles=off; expect "bench with a runtime switch" 2 "only works with run"
"$SAQUT" bench quiet.sqt >&- 2>.err; code=$?; [ "$code" = 0 ]; check "bench with stdout closed" $? "$code $(cat .err)"

# every NaN is written `nan`, in the executable too
printf 'import { sqrt } from "math";\nint main() { print(sqrt(-1.0) as string); print((-sqrt(-1.0)).toString()); return 0; }\n' > nan.sqt
run build nan.sqt -o nan.elf; got=$(./nan.elf)
[ "$got" = $'nan\nnan' ]; check "nan in the executable" $? "$got"

# The hint of a `print` of another type compiles when it is followed: `value` stands for the
# argument, `other` for a value of the same type, `name` for a field.
hinted() { # name, declarations, the argument
  printf '%s\nint main() { print(%s); return 0; }\n' "$2" "$3" > wrong.sqt
  run check wrong.sqt
  local hint=${err#*hint: }
  local call=${hint#*\`print(}
  call=${call%\`*}
  call=${call//value/$3}
  call=${call//other/$3Other}
  printf '%s\nint main() { print(%s; return 0; }\n' "$2" "$call" > hinted.sqt
  run check hinted.sqt
  [ "$code" = 0 ]; check "the print hint compiles: $1" $? "$(cat hinted.sqt) $err"
}
hinted "a struct" 'struct S { name : string; } const v : S = {name = "a"};' v

# An enum and an opt needed a hint before; now `print` writes them as they are.
written() { # name, declarations, the argument, what is printed
  printf '%s\nint main() { print(%s); return 0; }\n' "$2" "$3" > written.sqt
  run run written.sqt
  [ "$code" = 0 ] && [ "$out" = "$4" ]; check "print writes $1" $? "code=$code $out $err"
}
written "an enum" 'enum Color { Red } const v : Color = Color.Red;' v Red
written "a missing opt" 'const v : opt<bool> = null;' v null
written "a present opt" 'const v : opt<bool> = false;' v false

# exec
prints() { # name, text of the program, what it prints
  run exec "$2"
  [ "$code" = 0 ] && [ "$out" = "$3" ] && [ -z "$err" ]; check "exec: $1" $? "exit $code, out: $out, err: $err"
}
prints "an expression" '3 + 4 * 2' 11
prints "an empty text" '' ''
prints "blank lines" $'\n\n  ' ''
prints "only a comment" '// 1' ''
prints "only an import" 'import { abs } from "math";' ''
prints "an import and a call" 'import { abs } from "math"; abs(-5)' 5
prints "a file beside the working directory" 'import { seven } from "lib.sqt"; seven()' 7
prints "several lines" $'let a : int = 1;\nlet b : int = 2;\na + b\n' 3
prints "quotes, escapes, Turkish" '"Ğü \"ş\" \\ \n i"' $'Ğü "ş" \\ \n i'
prints "a text that starts with -" '-3' -3
# an array of literals needs no type, as where a generic works it out
prints "an int array" '[1, 2]' '[1, 2]'
prints "a nested array" '[[1, -2], [3]]' '[[1, -2], [3]]'
prints "a string array" '["a"]' '["a"]'
prints "a double array" '[1.5, -2.0]' '[1.5, -2]'
prints "an array after statements" 'let n : int = 1; [3]' '[3]'
prints "an array of variables with a type" 'let n : int = 1; let v : int[] = [n]; v' '[1]'
run exec '[1, "a"]'; expect "exec: a mixed array" 1 "the element type of this array literal is not known"
run exec '[1.5, 2]'; expect "exec: a double beside an int" 1 "the element type of this array literal is not known"
run exec '[]'; expect "exec: an empty array" 1 "the element type of this array literal is not known"
run exec '[5000000000]'; expect "exec: an array element out of int" 1 "int"
run exec '[1]; 2'; expect "exec: an array that is not the value" 1 "the element type of this array literal is not known"
run exec -O0 '-(2 + 1)'; [ "$code" = 0 ] && [ "$out" = -3 ]; check "exec: flags before the text" $? "$code $out $err"
prints "a bool" '1 == 1' true
prints "a double" '1.5 * 2.0' 3
prints "print comes first" 'print("a"); 5;' $'a\n5'
prints "a declaration prints nothing" 'let x : int = 1' ''
prints "an assignment prints nothing" 'let x : int = 1; x = 2' ''
prints "a void call" 'void v() { print("v"); } v()' v
prints "a struct" 'struct P { a : int; } let p : P = {a = 1}; p' ''
prints "a class value" 'class C { public a : int; C() { this.a = 1; } } new C()' ''
prints "an enum" 'enum E { A } E.A' ''
prints "a for that yields" 'for (let i : int = 0; i < 4; i += 1) { yield i * i; }' '[0, 1, 4, 9]'
prints "a for that yields, with ;" 'for (let i : int = 0; i < 2; i += 1) { yield i; };' '[0, 1]'
prints "for-each that yields" 'let a : int[] = [1, 2]; for (const e : int in a) { yield e + 1; }' '[2, 3]'
prints "several for" 'let t : int = 0; for (let i : int = 0; i < 3; i += 1) { t += i; } for (let i : int = 0; i < t; i += 1) { yield i; }' '[0, 1, 2]'
prints "a for without yield" 'for (let i : int = 0; i < 2; i += 1) { print("x"); }' $'x\nx'
prints "an if that yields" 'if (true) { yield 1; } else { yield 2; }' 1
prints "an if without else" 'if (false) { yield "s"; }' null
prints "a switch" 'let k : int = 2; switch (k) { case 2: yield "two"; default: yield "other"; }' two
prints "an empty array" 'let a : int[] = []; a' '[]'
prints "a string array" 'let a : string[] = ["x", "y"]; a' '["x", "y"]'
prints "a nested array" 'let a : int[][] = [[1], [2]]; a' '[[1], [2]]'
prints "an empty opt" 'let o : opt<int> = null; o' null
prints "a full opt" 'let o : opt<int> = 4; o' 4
prints "an opt array" 'let o : opt<int[]> = [1]; o' '[1]'
prints "a Result" 'int.parse("12")' 12
prints "a Result<void>" 'import { mkdir } from "fs"; mkdir("made")' ''
[ -d made ]; check "exec: it ran" $? ""
prints "? at the top" 'let x : int = int.parse("4")?; x + 1' 5
prints "a return inside a function" 'int f() { return 9; } f()' 9
prints "a return inside a lambda" 'int g(f : int()) { return f(); } g(int() { return 4; })' 4
prints "a return in a string and a comment" '"return" // return 3' return
prints "a thread" 'void w() { print("thread"); } spawn w();' thread
run exec 'if (true) { return 3; } 5'; [ "$code" = 3 ] && [ -z "$out$err" ]; check "exec: return is the exit code" $? "$code $out $err"
run exec 'if (false) { return 3; } print("after"); 5'; [ "$code" = 0 ] && [ "$out" = after ]; check "exec: with a return nothing is printed by itself" $? "$code $out $err"
run exec 'return;'; [ "$code" = 0 ] && [ -z "$out$err" ]; check "exec: a bare return" $? "$code $err"
run exec 'let x : int = int.parse("4")?; return x;'; [ "$code" = 4 ]; check "exec: ? beside return" $? "$code $err"
run exec 'let x : int = int.parse("y")?; return x;'; expect "exec: a failed ? beside return" 1 "not a valid number"
run exec 'int x = 1; print(x);'; expect "exec: a type before the name" 1 "write \`let x : int = 1;\`"
run exec 'main() { print(1); }'; expect "exec: a function without its type" 1 "has no return type"
run exec 'int.parse("x")'; expect "exec: a failed last call" 1 "the text is not a valid number"
[ -z "$out" ]; check "exec: a failed call prints no value" $? "$out"
run exec 'print("a"); let x : int = int.parse("y")?; print("no");'; expect "exec: a failed ?" 1 "not a valid number"
[ "$out" = a ]; check "exec: nothing after a failed ?" $? "$out"
run exec 'import { mkdir } from "fs"; mkdir("made")'; expect "exec: a failed Result<void>" 1 "mkdir"
run exec $'let z : int = 0;\n  1 / z'; expect "exec: a panic names the text" 101 "at <exec>:2:"
run exec 'let a : int = ;'; expect "exec: a syntax error" 1 "<exec>:1:15: error:"
run exec 'print("never"); x + 1'; expect "exec: a type error" 1 "<exec>:1:17: error: unknown name \`x\`"
[ -z "$out" ]; check "exec: nothing runs with an error" $? "$out"
run exec 'return "s";'; expect "exec: return of a string" 1 "<exec>:1:1: error: \`return\` in exec text gives the exit code, an int, found string"
[[ "$err" != *"exec text\` returns"* && "$err" != *__ ]]; check "exec: the code around the text is not named" $? "$err"
run exec 'const n : int = 1; [n]'; expect "exec: an array of variables without a type" 1 "element type"
run exec 'int main() { return 0; }'; expect "exec: its own main" 1 "\`main\` cannot be defined here"
run exec; expect "exec without a text" 2 "saqut exec \"<text>\""
run exec '1' '2'; expect "exec: two texts" 2 "extra argument '2'"
run exec '1' -o x; expect "exec with -o" 2 "-o belongs to build"
run exec --frobnicate '1'; expect "exec: unknown flag" 2 "unknown option --frobnicate"
run exec 'import { args } from "sys"; args()' -O0 -- -o '--'; [ "$out" = '["-o", "--"]' ]; check "exec: program arguments" $? "$code $out $err"

# L-1.1: a variable typed by its value and one with the written type give the same dumps. The
# untyped text is the typed one with each type replaced by spaces: lines and columns are the same.
mkdir untyped typed
printf 'export class Box<T> { public value : T; Box(value : T) { this.value = value; } }\nexport const limit : int = 7;\nexport const made : Box<int> = new Box<int>(2);\n' >typed/lib.sqt
printf 'import { Box, limit, made } from "lib.sqt";\nlet g : int = -5, w : Box<double> = new Box(1.5), h : int = 0xff;\nint main() {\n    let a : bool = true, s : string = "x", d : double = -2.5;\n    const b : Box<string> = new Box("y");\n    for (let i : int = 0; i < limit; i += 1) { g += i; }\n    print((g + made.value + h).toString() + s + b.value + w.value.toString() + d.toString());\n    if (a) { return 1; }\n    return 0;\n}\n' >typed/app.sqt
for file in lib.sqt app.sqt; do
  perl -pe 's/((?:let|const|,) +\w+)( : [\w<>]+)(?= =)/$1 . " " x length($2)/ge' typed/$file >untyped/$file
done
grep -q ':' untyped/lib.sqt && ! grep -qE '(let|const) +\w+ :' untyped/lib.sqt untyped/app.sqt
check "typed by the value: the untyped text has no written types" $? "$(cat untyped/app.sqt)"
for flags in --dump-hir --dump-lir --dump-llvm "--dump-llvm --debug"; do
  # shellcheck disable=SC2086
  (cd untyped && "$SAQUT" run $flags app.sqt >../untyped.dump 2>&1); untyped_code=$?
  # shellcheck disable=SC2086
  (cd typed && "$SAQUT" run $flags app.sqt >../typed.dump 2>&1); typed_code=$?
  [ "$untyped_code" = "$typed_code" ] && grep -q main untyped.dump && cmp -s untyped.dump typed.dump
  check "typed by the value: the same $flags" $? "$untyped_code $typed_code $(diff untyped.dump typed.dump | head -5)"
done

# A misspelled member: the closest name, also of a generic member, and none when nothing is close.
printf 'int main() {\n    let a : int[] = [1];\n    print(a.mxa());\n    return 0;\n}\n' >hint_member.sqt
run check hint_member.sqt; expect "misspelled member: the closest name" 1 'did you mean `max`? available: '
printf 'int main() {\n    let a : int[] = [1];\n    print(a.colour());\n    return 0;\n}\n' >hint_far.sqt
run check hint_far.sqt; expect "unknown member: the list" 1 'hint: available: '
# L-1.1: the hint of a missing type names the type when it is known and invents none otherwise.
printf 'int f() { return 1; }\nint main() {\n    let a = f();\n    return 0;\n}\n' >hint_known.sqt
run check hint_known.sqt; expect "missing type: the hint names the type" 1 'write `a : int`'
printf 'int main() {\n    let a = null;\n    return 0;\n}\n' >hint_unknown.sqt
run check hint_unknown.sqt; expect "missing type: no invented type" 1 'write `a : type`'
printf 'int main() {\n    let a = 3000000000;\n    return 0;\n}\n' >hint_wide.sqt
run check hint_wide.sqt; expect "wide literal: the hint writes the type" 1 'write the type: `let a : long = ...`'

# words of other languages: the hint says what to write, where the program is wrong anyway
body() { printf 'int f() { return 1; }\nint main() {\n%s\nreturn 0;\n}\n' "$1" >foreign.sqt; run check foreign.sqt; }
body 'var x = 1;';       expect "var: let" 1 'hint: `var` is not a saQut keyword: write `let x = ...;`'
body 'auto x = -2.5;';   expect "auto: let" 1 'write `let x = ...;`'
body 'final x = "s";';   expect "final: const" 1 '`final` is not a saQut keyword: write `const x = ...;`'
body 'val x = new Box();'; expect "val: const" 1 'write `const x = ...;`'
body 'var x = f();';     expect "var of a call: the type" 1 'write `let x : type = ...;`'
body 'var x = 1 + 1;';   expect "var of a sum: the type" 1 'write `let x : type = ...;`'
body 'var x = 1e5;';     expect "var of 1e5: the type" 1 'write `let x : type = ...;`'
body 'val x : int = 1;'; expect "val with a type" 1 'write `const x : type = ...;`'
body 'final x;';         expect "final without a value" 1 'write `let x : type;`'
body 'for (var i = 0; i < 3; i += 1) {}'; expect "var in a for header" 1 'write `let i = ...;`'
body 'for (val e : int in [1]) {}'; expect "val in a for-each" 1 '`val` is not a saQut keyword: write `const`'
[ "$(grep -c ' error: ' .err)" = 1 ]; check "val in a for-each: one error" $? "$err"
printf 'var x = 1' >foreign.sqt; run check foreign.sqt; expect "var at the end of the file" 1 'write `let x = ...;`'
printf 'int main() { var x' >foreign.sqt; run check foreign.sqt; expect "half a line" 1 'write `let x : type;`'
body 'let x : int = 1 let y : int = 2;'; expect "another missing ; keeps its hint" 1 'hint: add `;`'
body 'print(1) var x = 1;'; expect "var behind an expression: its own ; first" 1 'hint: add `;`'
for word in func function def; do
  printf '%s f(a : int) { }\nint main() { return 0; }\n' $word >foreign.sqt
  run check foreign.sqt; expect "$word: the return type comes first" 1 'hint: a function starts with its return type: `int f(a : int) { ... }`'
  printf '%s f(a, b) { return a; }\nint main() { return 0; }\n' $word >foreign.sqt
  run check foreign.sqt; expect "$word without types" 1 "\`$word\` does not start a saQut function"
  printf '%s f() : int { return 1; }\nint main() { return 0; }\n' $word >foreign.sqt
  run check foreign.sqt; expect "$word with a type behind" 1 'a function starts with its return type'
done
printf 'def f(x):\n    return x\nint main() { return 0; }\n' >foreign.sqt
run check foreign.sqt; expect "python def" 1 'a function starts with its return type'

# a forgotten name of a file the program imports already: the editor's hint, on the command line
mkdir -p own/deep
printf 'export int seven() { return 7; }\nexport int eight() { return 8; }\nint hidden() { return 0; }\n' >own/deep/numbers.sqt
printf 'export int nine() { return 9; }\n' >own/elsewhere.sqt
own() { printf 'import { seven } from "deep/numbers.sqt";\nint main() { return %s + seven(); }\n' "$1" >own/app.sqt; run check own/app.sqt; }
own 'eight()';  expect "own file: the hint" 1 'hint: import it: import { eight } from "deep/numbers.sqt";'
own 'hidden()'; expect "own file: a private name" 1 '`hidden` is in deep/numbers.sqt but is not exported'
own 'nine()';   expect "a file the program does not import" 1 "unknown function \`nine\`"
[[ "$err" != *elsewhere* && "$err" != *hint* ]]; check "a file the program does not import is not read" $? "$err"
own 'eight()'; run run own/app.sqt; expect "own file: run has the hint too" 1 'import { eight } from "deep/numbers.sqt";'
printf 'export int back() { return missing(); }\n' >own/deep/back.sqt
printf 'import { back } from "deep/back.sqt";\nexport int missing() { return 1; }\nint main() { return back(); }\n' >own/app.sqt
run check own/app.sqt; expect "the path is relative to the file that needs it" 1 'import { missing } from "../app.sqt";'

# an unknown type: one message, its import hint where a known file has it
printf 'export struct Point { x : int; }\nexport class Box<T> { public v : T; Box(v : T) { this.v = v; } }\nexport enum Shade { Dark }\nexport interface Show { string show(); }\nexport int one() { return 1; }\n' >own/shapes.sqt
typed() { printf 'import { one } from "shapes.sqt";\nint main() { %s return one(); }\n' "$1" >own/app.sqt; run check own/app.sqt; }
for name in Point Shade Show; do
  typed "let v : $name = {x = 1};"; expect "unimported $name" 1 "unknown type \`$name\` [UndefinedType]"$'\n'"  hint: import it: import { $name } from \"shapes.sqt\";"
  [ "$(grep -c ' error: ' .err)" = 1 ]; check "unimported $name: one error" $? "$err"
done
typed 'let b : Box<int> = new Box(1);'; expect "unimported generic class" 1 'hint: import it: import { Box } from "shapes.sqt";'
[[ "$err" != *"type arguments"* && "$err" != *"declare it first"* ]]; check "unimported generic class: says unknown" $? "$err"
typed 'let p : Piont[] = [{x = 1}];'; expect "misspelt type" 1 'unknown type `Piont`'
[[ "$err" != *hint* ]]; check "misspelt type: no hint is made up" $? "$err"
typed 'let n : int<int> = 1;'; expect "a primitive with arguments" 1 '`int` takes no type arguments'

# the diagnostic limit: warnings never hide an error
{ echo 'int main() {'; for _ in $(seq 110); do echo ';;'; done; echo 'let a : int = "x"; return a; }'; } > many.sqt
for command in check run build; do
  if [ $command = build ]; then run build many.sqt -o many.elf; else run $command many.sqt; fi
  [ "$code" = 1 ] && [[ "$err" == *"error: cannot initialize"* && "$err" != *"internal compiler error"* ]]
  check "$command: an error after 110 warnings is shown" $? "$code $(tail -3 .err)"
done
{ echo 'int main() {'; for _ in $(seq 110); do echo ';;'; done; echo 'print("ran"); return 3; }'; } > warned.sqt
run run warned.sqt; [ "$code" = 3 ] && [ "$out" = ran ] && [ -z "$err" ]
check "110 warnings: run shows none" $? "$code $out $(tail -3 .err)"
run build warned.sqt -o warned.elf; [ "$code" = 0 ] && [ "$(grep -c warning: .err)" = 100 ] && [[ "$err" != *"too many"* ]]
check "110 warnings: build shows 100" $? "$code $(tail -3 .err)"
{ echo 'int main() {'; for _ in $(seq 110); do echo 'x = 1;'; done; echo 'let b : int = "y"; return 0; }'; } > errors.sqt
run run errors.sqt; [ "$code" = 1 ] && [ "$(grep -c ' error: ' .err)" = 100 ] && [[ "$err" == *"too many errors"* ]]
check "110 errors and one more: stops with 100 and the note" $? "$code $(tail -3 .err)"
{ echo 'int main() {'; for _ in $(seq 100); do echo 'x = 1;'; done; echo 'return 0; }'; } > exact.sqt
run check exact.sqt; [ "$code" = 1 ] && [ "$(grep -c ' error: ' .err)" = 100 ] && [[ "$err" != *"too many"* ]]
check "exactly 100 errors: no note" $? "$code $(tail -3 .err)"

# a `Map` or a `Set` stays in its thread: the hint names what travels (K-160)
run check "$TESTS/sqt/error_map_send.sqt"
[[ "$err" == *'hint: send its contents: `entries()`'* && "$err" == *'hint: send its contents: `items()`'* ]]
check "sending a Map or a Set says what to send instead" $? "$err"

# `--cpu` (K-167): build and ir only, one known name, once; tests/cpu.sh runs what it builds
if [ "$(uname -m)" = x86_64 ]; then
  names="v1, v2, v3, v4, native, skylake, znver3"
  run build app.sqt -o cpu.elf --cpu; expect "--cpu without a name" 2 "--cpu needs a processor name"
  run build app.sqt --cpu -o cpu.elf; expect "--cpu followed by a flag" 2 "--cpu needs a processor name"
  run build app.sqt -o cpu.elf --cpu v1 --cpu v2; expect "--cpu twice" 2 "--cpu is given twice"
  for wrong in V3 x86-64-v3 haswell v5 v; do
    run build app.sqt -o cpu.elf --cpu $wrong; expect "--cpu $wrong" 2 "unknown --cpu '$wrong' ($names)"
  done
  [ ! -e cpu.elf ]; check "a refused --cpu builds nothing" $? ""
  for command in "run app.sqt" "app.sqt" "bench app.sqt" "exec 1" "check app.sqt" "docs"; do
    # shellcheck disable=SC2086
    run $command --cpu v1; expect "--cpu with $command" 2 "--cpu belongs to build and ir"
    [ -z "$out" ]; check "--cpu with $command: nothing runs" $? "$out"
  done
  run run args.sqt -- --cpu v9; [ "$code" = 0 ] && [ "$out" = $'<--cpu>\n<v9>' ]; check "--cpu after -- is the program's" $? "$code $out $err"
  for flags in "-O0" "--debug" "-O0 --debug" "--trace"; do
    # shellcheck disable=SC2086
    run build app.sqt -o cpu.elf --cpu v2 $flags; [ "$code" = 0 ] && ./cpu.elf >/dev/null; [ $? = 3 ]; check "build --cpu v2 $flags" $? "$code $err"
  done
  run build --cpu native app.sqt -o cpu.elf; [ "$code" = 0 ] && ./cpu.elf >/dev/null; [ $? = 3 ]; check "--cpu before the file" $? "$code $err"
  # the attributes are in the whole module only, which --dump-llvm writes to stderr
  run ir ir.sqt --cpu v3 --dump-llvm; [[ "$err" == *'"target-cpu"="x86-64-v3"'* ]]; check "ir --cpu v3" $? "$code"
  run ir ir.sqt --cpu znver3 --dump-llvm; [[ "$err" == *'"target-features"="+sse4a"'* && "$err" == *'"tune-cpu"="znver3"'* ]]; check "ir --cpu znver3" $? "$code"
  run ir ir.sqt --dump-llvm; [[ "$err" != *'"tune-cpu"'* && "$err" != *'"target-cpu"="x86-64'* ]]; check "ir without --cpu: this computer's processor" $? "$code"
  run ir ir.sqt --cpu v9; expect "ir --cpu v9" 2 "unknown --cpu 'v9'"
fi

# what was printed goes out when the program has nothing left to run, to a file as to a pipe: a
# server stopped by a signal has not lost its log
printf 'import { sleep } from "thread";\nint main() { print("listening"); sleep(60000); return 0; }\n' >idle.sqt
printf 'import { sleep } from "thread";\nvoid other() { sleep(60000); }\nint main() { spawn other(); sleep(20); print("listening"); sleep(60000); return 0; }\n' >idle_many.sqt
printf 'import { sleep } from "thread";\nint main() { print("a"); sleep(100); print("b"); return 0; }\n' >unread.sqt
logged() { # name, workers, command...
  local name=$1 workers=$2 line='' pid
  shift 2
  : >log
  SAQUT_WORKERS=$workers "$@" >log 2>/dev/null &
  pid=$!
  for _ in $(seq 100); do [ -s log ] && break; read -r -t 0.1 <> <(:); done
  kill -TERM $pid; wait $pid 2>/dev/null
  [ "$(cat log)" = listening ]; check "$name, a file" $? "$(cat log)"
  rm -f fifo; mkfifo fifo; exec 3<>fifo
  SAQUT_WORKERS=$workers "$@" >fifo 2>/dev/null &
  pid=$!
  read -r -t 10 line <&3
  kill -TERM $pid; wait $pid 2>/dev/null; exec 3>&-
  [ "$line" = listening ]; check "$name, a pipe" $? "$line"
}
for program in idle idle_many; do
  run build $program.sqt -o $program.elf
  for workers in 1 4; do
    logged "idle output of run $program, $workers workers" $workers "$SAQUT" run $program.sqt
    logged "idle output of built $program, $workers workers" $workers ./$program.elf
  done
done
# a pipe whose reader left ends the program where it did before: at the end, by SIGPIPE
run build unread.sqt -o unread.elf
for command in "$SAQUT run unread.sqt" ./unread.elf; do
  rm -f fifo; mkfifo fifo; exec 3<>fifo 4>fifo 3>&-
  env --default-signal=PIPE $command >&4 2>.err; code=$?
  exec 4>&-
  [ $code = 141 ]; check "output nobody reads: $command" $? "$code"
done

if [ "$failures" = 0 ]; then echo "cli tests: $checks checks passed"; else echo "cli tests: $failures failed"; fi
exit $((failures != 0))
