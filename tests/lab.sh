#!/bin/bash
# `saqut lab` (DECISIONS.md K-179): programs that try to break the counting, the tree and the
# report. No check depends on an exact time.   usage: tests/lab.sh <path-to-saqut>
SAQUT=$(realpath "${1:-build/saqut}")
ROOT=$(cd "$(dirname "$0")/.." && pwd)
export ASAN_OPTIONS=verify_asan_link_order=0
export LC_ALL=C
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1
cp "$ROOT"/tests/lab/*.sqt .
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] lab: $1: $3"; failures=$((failures + 1)); fi
}
lab() { # arguments after `lab`: $code, $out, $err and $report
  rm -f report.txt
  SAQUT_LAB_FOLD=${fold:-0} timeout 120 "$SAQUT" lab "$@" >.out 2>.err </dev/null
  code=$?
  out=$(cat .out)
  err=$(cat .err)
  report=$(cat report.txt 2>/dev/null)
}
# the lines of the call tree as "depth total self waited calls name"; a folded line has no name
tree() {
  awk '/^call tree/ { f = 1; getline; next } /^$/ || /^node limit/ { f = 0 }
    f { rest = substr($0, 51); match(rest, /^ */); depth = RLENGTH / 2; name = substr(rest, RLENGTH + 1)
        sub(/  .*/, "", name); calls = substr($0, 37, 12) + 0
        printf "%d|%s|%s|%s|%d|%s\n", depth, $1, $2, $3, calls, name }' report.txt
}
# column (2 total, 3 self, 4 waited, 5 calls) summed over the entries of a name
column() { tree | awk -F'|' -v name="$2" -v c="$1" '$6 == name { s += $c } END { print s + 0 }'; }
entries() { tree | awk -F'|' -v name="$1" '$6 == name { n++ } END { print n + 0 }'; }
# calls of a function over all threads, from "most called"
counted() {
  awk -v name="$1" '/^most called/ { f = 1; getline; next } /^$/ { f = 0 }
    f && $3 == name { s = $1 } END { print s + 0 }' report.txt
}
section() { awk -v title="$1" 'index($0, title) == 1 { f = 1; next } /^$/ { f = 0 } f' report.txt; }
is() { # name, got, wanted
  [ "$2" = "$3" ]
  check "$1" $? "got '$2', wanted '$3'
$report"
}
at_least() { # name, value, least
  awk -v a="$2" -v b="$3" 'BEGIN { exit !(a + 0 >= b + 0) }'
  check "$1" $? "got $2, wanted at least $3
$report"
}
# no entry is shorter than its children or than its own and waiting time together
consistent() {
  tree | awk -F'|' '
    { depth = $1; total[NR] = $2; if ($3 + $4 > $2 + 0.002) bad = 1
      if (depth > 0) sum[parent[depth - 1]] += $2; parent[depth] = NR; kids[NR] = 0 }
    END { for (i in sum) if (sum[i] > total[i] + 0.002 * NR) bad = 1; exit bad }'
  check "$1: children are not longer than their parent" $? "$report"
}
same_as_run() { # file: stdout and exit code are those of `run`
  timeout 60 "$SAQUT" run "$1" >.run 2>/dev/null </dev/null
  local expected=$?
  lab "$1" -o report.txt
  is "$1: exit code" "$code" "$expected"
  is "$1: output" "$out" "$(cat .run)"
}

same_as_run recursion.sqt
is "fib calls" "$(counted fib)" 1973
is "fib entries" "$(entries fib)" 1
is "fib calls in the tree" "$(column 5 fib)" 1973
is "isEven calls" "$(counted isEven)" 1500001
is "isOdd calls" "$(counted isOdd)" 1500000
[ "$(entries isEven)" -le 1 ] && [ "$(entries isOdd)" -le 1 ]
check "mutual recursion adds no depth" $? "$report"
is "deep recursion calls" "$(counted depth)" 20001
is "deep recursion entries" "$(entries depth)" 1
consistent recursion.sqt

same_as_run early.sqt
is "method calls" "$(counted Counter.note)" 100
is "quarter calls" "$(counted quarter)" 100
is "half calls" "$(counted half)" 150
is "generic copies are one function" "$(section 'most called' | grep -c ' first<')" 2
is "never reached" "$(section 'never reached' | awk '{ print $1 }')" neverCalled
consistent early.sqt

same_as_run culprit.sqt
is "a function with a loop has its own entry" "$(entries slowPart)" 1
awk -v a="$(column 3 slowPart)" -v b="$(column 3 produce)" 'BEGIN { exit !(a > 10 * b) }'
check "the time is charged to the function that spends it" $? "$report"
is "a tiny helper is still inlined" "$(entries tiny)" 0

same_as_run threads.sqt
is "no call of a thread is lost" "$(counted step)" 320000
is "threads" "$(sed -n 's/^run time .*, \([0-9]*\) threads$/\1/p' report.txt)" 18
is "one group for one spawn" "$(tree | grep -cE 'threads? spawned at ')" 2
grep -q '|16 threads spawned at threads.sqt:' <(tree)
check "the threads of one spawn are counted" $? "$report"
at_least "sleeping is waiting" "$(column 4 slow)" 60
at_least "waiting on a channel is waiting" "$(column 4 main)" 60
at_least "sleeps of sixteen threads" "$(column 4 work)" 320
awk -v s="$(column 3 slow)" 'BEGIN { exit !(s < 30) }'
check "sleeping is not running" $? "$report"
is "never reached lists your functions only" "$(section 'never reached' | awk '{ print $1 }')" none
consistent threads.sqt

same_as_run callback.sqt
is "callback calls" "$(counted handle)" 2
tree | grep -q '|callback thread'
check "callback thread has a tree" $? "$report"

lab thread_panic.sqt -o report.txt
is "thread panic: exit" "$code" 0
is "thread panic: the program goes on" "$out" "still here"
is "thread panic: the function is counted" "$(counted boom)" 1
at_least "thread panic: open entries are closed" "$(column 4 bad)" 15
consistent thread_panic.sqt

same_as_run panic.sqt
is "panic: exit" "$code" 101
grep -q '^panic: ' .err
check "panic: the message stays" $? "$err"
is "panic: counted" "$(counted boom)" 1
at_least "panic: a thread that still waits is in the report" "$(column 4 idle)" 5
consistent panic.sqt

rm -f report.txt
printf 'typed\n' | "$SAQUT" lab exit.sqt -o report.txt -- one two >.out 2>.err
is "exit: code" $? 7
is "exit: input and arguments" "$(cat .out)" "typed
one,two"
report=$(cat report.txt)
is "exit: counted" "$(counted leave)" 1

lab extern.sqt
is "report on stderr without -o" "$(printf '%s\n' "$err" | head -1)" "saQut lab report"
printf '%s\n' "$err" >report.txt
report=$err
is "extern calls" "$(column 5 'extern abs')" 1000

lab empty.sqt -o report.txt
is "empty: exit" "$code" 0
is "empty: main" "$(counted main)" 1

lab overflow.sqt -o report.txt
is "overflow: exit" "$code" 101
at_least "overflow: calls counted" "$(counted down)" 1000

export SAQUT_LAB_NODES=4
same_as_run paths.sqt
grep -q '^node limit 4 reached: ' report.txt
check "node limit is said" $? "$report"
grep -q '(other: entries over the limit)' report.txt
check "node limit has an entry for the rest" $? "$report"
is "node limit: calls are still counted" "$(counted leaf)" 5
unset SAQUT_LAB_NODES

fold=1 lab recursion.sqt -o report.txt
grep -q 'below the fold' report.txt
check "small entries are folded" $? "$report"

lab recursion.sqt -o recursion.sqt
is "the report never overwrites the program" "$code" 2
grep -q 'fib' recursion.sqt
check "the program is still there" $? ""

lab recursion.sqt --debug
is "--debug is refused" "$code" 2
is "not in the help" "$("$SAQUT" help | grep -c 'saqut lab')" 0

echo "lab: $((checks - failures))/$checks checks passed"
[ "$failures" = 0 ]
