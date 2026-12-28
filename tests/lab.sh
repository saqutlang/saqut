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
# the wake-up time is fixed before the thread stops running: the wait alone is a little shorter
at_least "a sleep takes its whole time" "$(column 2 slow)" 60
at_least "sleeping is waiting" "$(column 4 slow)" 59
at_least "waiting on a channel is waiting" "$(column 4 main)" 60
at_least "sleeps of sixteen threads" "$(column 4 work)" 320
awk -v s="$(column 3 slow)" 'BEGIN { exit !(s < 30) }'
check "sleeping is not running" $? "$report"
is "never reached lists your functions only" "$(section 'never reached' | awk '{ print $1 }')" ""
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

# ---- waiting
# the `by kind` lines: total milliseconds and number of one kind
kind_ms() { section 'waiting (' | awk -v k="$1" '{ n = $0; sub(/^ *[0-9]+ +[0-9.]+  /, "", n); if (n == k) s = $2 } END { print s + 0 }'; }
kind_waits() { section 'waiting (' | awk -v k="$1" '{ n = $0; sub(/^ *[0-9]+ +[0-9.]+  /, "", n); if (n == k) s = $1 } END { print s + 0 }'; }
# the rows of the channel table: waits(send) ms waits(receive) ms values held capacity channel
channels() { section 'channels (the one' | awk '$1 ~ /^[0-9]+$/ && NF >= 9'; }
close_to() { # name, a, b: equal up to what rounding to microseconds loses
  awk -v a="$2" -v b="$3" 'BEGIN { d = a - b; if (d < 0) d = -d; exit !(d < 0.05) }'
  check "$1" $? "$2 and $3 differ
$report"
}
agrees() { # file: the tree, the kinds and the channel table tell the same
  local send receive
  send=$(kind_ms 'channel send')
  receive=$(kind_ms 'channel receive')
  close_to "$1: sends in the tree and by kind" "$(column 4 channel.send)" "$send"
  close_to "$1: receives in the tree and by kind" "$(column 4 channel.receive)" "$receive"
  close_to "$1: sends by channel and by kind" "$(channels | awk '{ s += $2 } END { print s + 0 }')" "$send"
  close_to "$1: receives by channel and by kind" "$(channels | awk '{ s += $4 } END { print s + 0 }')" "$receive"
}

same_as_run channels.sqt
agrees channels.sqt
is "the clogging channel is first, with its line" "$(channels | head -1 | awk '{ print $7, $NF }')" "1 (channels.sqt:24)"
at_least "its senders waited for the slow receiver" "$(channels | head -1 | awk '{ print $2 }')" 30
section 'channels (the one' | grep -q 'senders wait most in produce  channels.sqt:16'
check "the waiting function and line are named" $? "$report"
section 'channels used on one side only' | grep -q 'channels.sqt:26): sent to, never received from'
check "written and never read" $? "$report"
section 'channels used on one side only' | grep -q 'channels.sqt:27): received from, never sent to'
check "read and never written" $? "$report"
is "values through a channel" "$(channels | awk '/channels.sqt:24\)/ { print $5 }')" 10
is "capacity 100 channel held values" "$(channels | awk '/channels.sqt:23\)/ { print $6 >= 1 }')" 1
grep -q 'channel send on channel #2 (channels.sqt:24), produce  channels.sqt:16, thread spawned' report.txt
check "a long wait says what, where and which thread" $? "$report"
grep -q '^busiest second: second 0,' report.txt
check "busiest second" $? "$report"

export SAQUT_LAB_MIN_WAIT=100000
lab channels.sqt -o report.txt
is "a high threshold lists no wait" "$(grep -c '^longest waits' report.txt)" 0
at_least "but still counts them" "$(kind_waits 'channel send')" 8
unset SAQUT_LAB_MIN_WAIT

same_as_run crowd.sqt
agrees crowd.sqt
# 15 values and 6 ends: at most 21 receives of the workers' channel
[ "$(channels | awk '/crowd.sqt:25\)/ { print $3 }')" -le 21 ]
check "a receive woken several times waited once" $? "$report"
[ "$(kind_waits 'channel receive')" -le "$(column 5 channel.receive)" ]
check "no more waits than operations" $? "$report"
[ "$(kind_waits 'channel send')" -le "$(column 5 channel.send)" ]
check "no more waits than sends" $? "$report"

same_as_run mutex.sqt
is "mutex locks" "$(section 'mutexes' | awk '/mutex #/ { print $1 }')" 8
at_least "waiting for a lock" "$(kind_ms mutex)" 50
at_least "the longest hold" "$(section 'mutexes' | awk '/mutex #/ { print $4 }')" 40
section 'mutexes' | grep -q 'held longest by slowHolder  mutex.sqt:4'
check "who held the lock longest" $? "$report"
section 'mutexes' | grep -q 'threads wait most in quick  mutex.sqt:13'
check "who waited for it" $? "$report"

lab poison.sqt -o report.txt
is "poison: the program goes on" "$out" on
at_least "poison: the waiter's wait ended" "$(kind_ms mutex)" 15
at_least "poison: the dead thread's sleep" "$(kind_ms sleep)" 80

same_as_run unfinished.sqt
is "unfinished waits are listed" "$(grep -c '(still waiting at the end)' report.txt)" 2
at_least "unfinished receive is counted" "$(kind_ms 'channel receive')" 10
at_least "unfinished send is counted" "$(kind_ms 'channel send')" 10
agrees unfinished.sqt

same_as_run site.sqt
grep -q 'sleep, nap  site.sqt:5, main thread' report.txt
check "an inlined function keeps its own line" $? "$report"
same_as_run byvalue.sqt
grep -q 'files and processes, run  byvalue.sqt:5[^,]*, main thread' report.txt
check "a wait with no line of its own names the function" $? "$report"
fold=1 same_as_run waiter.sqt
tree | grep -q '|napper$'
check "a function that only waits is not folded" $? "$report"

# ---- the scheduler
card() { section 'scheduler'; }
number() { sed -n "s/.*$1: \([0-9]*\).*/\1/p" report.txt | head -1; }
same_as_run busy.sqt
grep -qE '^Threads were ready but waiting for a processor [0-9.]+ % of the time$' report.txt
check "the summary line" $? "$report"
at_least "ready threads waited" "$(sed -n 's/.*waiting for a processor \([0-9]*\)\..*/\1/p' report.txt)" 30
at_least "forced switches" "$(number 'forced to give up the processor')" 3
card | grep -q 'spin (busy.sqt:'
check "the longest runs name the function" $? "$report"
[ "$(card | awk '/^longest runs/ { f = 1; getline; next } f && NF { n++; if ($1 >= 5) long++ } END { print (n == 10 && long == 10) }')" = 1 ]
check "the ten longest runs are the long ones" $? "$report"
SAQUT_WORKERS=4 lab hop.sqt -o report.txt
at_least "workers are listed" "$(card | awk 'NF >= 4 && $1 ~ /^[0-9]+$/' | grep -c .)" 4
at_least "threads move between workers" "$(number 'moved to another worker')" 1
at_least "threads are taken from other workers" "$(number "from another worker's queue")" 1
at_least "workers without work while threads waited" "$(sed -n 's/^workers not running a thread while another was ready: \([0-9]*\)\..*/\1/p' report.txt)" 10

# ---- waits of other kinds
same_as_run others.sqt
for kind in yield network 'wait for threads'; do
  at_least "waits of kind $kind" "$(kind_waits "$kind")" 1
done
SAQUT_WORKERS=1 lab busy.sqt -o report.txt
at_least "preempted waits" "$(kind_waits preempted)" 3

# ---- how often
externs() { section 'calls into C'; }
latest() { section 'last calls into C' | grep -E '^ +[0-9.]+ +[0-9.]+  '; }
references() { section 'reference counts'; }
same_as_run often.sqt
is "calls of a C function" "$(externs | awk '$NF == "crc32" && $1 ~ /^[0-9]+$/ { print $1 }')" 39
externs | grep -q 'called most by early  often.sqt:16 (39 times)'
check "the place that calls most" $? "$report"
is "the last calls are thirty" "$(latest | grep -c .)" 30
is "the latest call is among them" "$(latest | grep -c 'adler32, late  often.sqt:20')" 1
is "references counted in a function" "$(references | awk '/  build  / { print $1, $2; exit }')" "999 999"
is "references of values put into an array" "$(references | awk '/  keep  / { print $1; exit }')" 100
is "references by type" "$(references | awk '$3 == "Node" { print $1 }')" 1099
is "allocations of a function" "$(section 'allocations' | awk '/  build  / { print $1, $2 }')" "1000 32000"

# ---- a run is named after what had most of it, not after where it ended
same_as_run single_run.sqt
is "the run of a lone thread" "$(section 'longest runs' | awk '/\.sqt:/ { print $2; exit }')" work

# ---- what things are called
same_as_run names.sqt
[ "$(grep -c 'called most by main  names.sqt:[0-9]* via openssl:[0-9]' report.txt)" = 7 ]
check "a C call inside the library names the program's line and the library's" $? "$report"
section 'last calls into C' | grep -q 'extern ERR_clear_error, main  names.sqt:[0-9]* via openssl:'
check "so does the list of the last calls" $? "$report"
is "no place is unknown" "$(grep -c 'unknown place' report.txt)" 0
section 'longest runs' | grep -q 'crunch (names.sqt:'
check "a run is named after what had most of it" $? "$report"
[ "$(section 'longest runs' | grep -c 'crunch (names.sqt:')" -ge 3 ]
check "the long runs are crunch's" $? "$report"
is "no name of the compiler's own" "$(grep -cE '__|\bm[0-9]+\.|\.of\.|sqt\.[A-Za-z]|array<|spawn\.arguments' report.txt)" 0
for type in 'channel<int>' 'byte\[\]' 'Item\[\]' 'spawn arguments' 'Hasher'; do
  section 'reference counts' | grep -q "  $type\$"
  check "type $type" $? "$report"
done
grep -q '^a new object starts with one reference, so decrements outnumber increments)$' report.txt
check "the counts explain themselves" $? "$report"
same_as_run recursion.sqt
is "no section about what the program does not use" "$(grep -cE '^(channels |mutexes |calls into C|last calls|waiting \()' report.txt)" 0

# ---- live pictures (docs/research/lab-live.md)
picture() { # file: what readlive.sqt prints of it
  timeout 60 "$SAQUT" run readlive.sqt -- "$1" 2>&1
}
field() { picture "$1" | awk -v k="$2" '$1 == k { print $2; exit }'; }

rm -rf pictures && mkdir pictures
timeout 60 "$SAQUT" lab live.sqt --live pictures/now.json -o report.txt >/dev/null 2>&1 &
running=$!
taken=0
while kill -0 $running 2>/dev/null; do
  if [ -s pictures/now.json ]; then
    cp pictures/now.json pictures/$((taken += 1)).json
  fi
  sleep 0.15
done
wait $running
is "live: the program ends well" $? 0
at_least "pictures taken while it ran" "$taken" 8
invalid=0 backwards=0 last=0 time=0 busy=0
for i in $(seq 1 $taken); do
  picture pictures/$i.json >one.txt || invalid=$((invalid + 1))
  sequence=$(awk '$1 == "sequence" { print $2 }' one.txt)
  now=$(awk '$1 == "ms" { print $2 }' one.txt)
  [ "${sequence:-0}" -ge "$last" ] && [ "${now:-0}" -ge "$time" ] || backwards=$((backwards + 1))
  last=${sequence:-0} time=${now:-0}
  # a picture taken inside the long loop, which makes no call
  spun=$(awk '$1 == "spin" { print $2 }' one.txt)
  [ "$(awk '$1 == "ended" { print $2 }' one.txt)" = false ] && [ "${spun:-0}" -ge 100 ] && busy=1
done
is "every picture is whole" "$invalid" 0
is "numbers and times only grow" "$backwards" 0
is "a running function has its time before it returns" "$busy" 1
at_least "the number advances" "$last" 8
is "the last picture says it is the end" "$(field pictures/now.json ended)" true
is "its version" "$(field pictures/now.json version)" 2
is "a short window" "$([ "$(field pictures/now.json sleeps1s)" -lt 20 ] && echo yes)" yes
is "a longer window" "$(field pictures/now.json sleeps10s)" 20
at_least "the waits at a channel in a minute" "$(field pictures/now.json received)" 19
is "the calls into C" "$(field pictures/now.json externs)" 20
is "their totals" "$(field pictures/now.json total)" 20
is "workers in the order of their numbers" "$(field pictures/now.json ordered)" true
at_least "the workers" "$(field pictures/now.json workers)" 1
at_least "memory" "$(field pictures/now.json allocations)" 1

rm -f pictures/*
"$SAQUT" lab live.sqt --live pictures/now.json -o report.txt >/dev/null 2>&1 &
running=$!
sleep 1.5
kill -9 $running
wait $running 2>/dev/null
is "a killed program: the last picture is whole" "$(field pictures/now.json ended)" false
at_least "and recent" "$(field pictures/now.json sequence)" 4

lab many.sqt --live pictures/many.json -o report.txt
is "a picture holds 200 entries at most" "$(field pictures/many.json nodes)" 200

lab live.sqt --live /nonexistent/now.json -o report.txt
is "an unwritable path: exit" "$code" 2
grep -q "^saqut lab: cannot write the live file '/nonexistent/now.json': " .err
check "an unwritable path is said" $? "$err"
is "and nothing has run" "$out" ""

rm -rf pictures && mkdir pictures
SAQUT_LAB_LIVE=$PWD/pictures/unasked.json lab recursion.sqt -o report.txt
is "without --live nothing is written" "$(ls pictures)" ""
rm -rf pictures one.txt

# ---- a program that is stopped from outside
stopped() { # signal number, expected exit status
  rm -rf pictures report.txt && mkdir pictures
  (ulimit -c 0; exec timeout 60 "$SAQUT" run stopped.sqt -- "$1") >/dev/null 2>&1
  is "stopped by $1: run" $? "$2"
  (ulimit -c 0; exec timeout 60 "$SAQUT" lab stopped.sqt --live pictures/now.json -o report.txt -- "$1") >.out 2>&1
  is "stopped by $1: lab exits as run does" $? "$2"
  grep -q '^call tree' report.txt
  check "stopped by $1: the report is written" $? "$(cat .out)"
  is "stopped by $1: the last picture" "$(field pictures/now.json ended)" true
}
stopped 15 143
picture pictures/now.json >one.txt
told() { awk -v k="$1" '$1 == k { $1 = ""; sub(/^ /, ""); print; exit }' one.txt; }
is "a sender waits now" "$(told senderWaiting)" 1
is "where it waits" "$(told senderPlace)" "stuck stopped.sqt:11"
is "its window" "$(told senderMinute)" 1
is "a receiver waits now" "$(told receiverWaiting)" 1
is "where the receiver waits" "$(told receiverPlace)" "starved stopped.sqt:14"
is "a picture lists 50 channels" "$(told channels)" 50
is "the rest are added up" "$(told others)" 7
is "every call into C is in the total" "$(told total)" 35
is "but only the last 30 are listed" "$(told externs)" 30
stopped 2 130
stopped 1 129
stopped 3 131

timeout 60 "$SAQUT" lab own.sqt -o report.txt >.out 2>&1
is "an own handler: exit" $? 0
is "an own handler gets the signal" "$(cat .out | head -1)" "got 15"

rm -f report.txt
timeout 60 "$SAQUT" lab twice.sqt -o report.txt >.out 2>&1
is "the second Ctrl-C: exit" $? 130
grep -q '^call tree' report.txt
check "the second Ctrl-C: the report is written" $? "$(cat .out)"

timeout 60 env --ignore-signal=INT "$SAQUT" lab ignored.sqt -o report.txt >.out 2>&1
is "an ignored signal stays ignored" "$(head -1 .out)" alive

same_as_run busy.sqt
grep -qE '^ +[0-9.]+  [a-zA-Z]+ \(busy.sqt:[0-9]+\)$' report.txt
check "a definition line is said to be one" $? "$report"
rm -rf pictures one.txt

# ---- found without running
listed() { # heading: its rows
  awk -v head="$1" 'index($0, head) == 1 { on = 1; next } /^$/ { on = 0 } on' report.txt
}
lab unused.sqt -o report.txt
is "unused: exit" "$code" 0
is "never called" "$(listed 'never called anywhere' | awk '{ print $1 }' | tr '\n' ' ')" \
  "forgotten recursive lonely Square.spare Box.unread "
is "exported and not called here" "$(listed 'exported and not called' | awk '{ print $1 }' | tr '\n' ' ')" \
  "offered "
listed 'never called anywhere' | grep -q '  forgotten  unused.sqt:[0-9]*$'
check "an unused function is named with its place" $? "$report"
is "the largest function first" "$(listed 'largest functions' | awk 'NR == 2 { print $1, $2 }')" "17 main"
is "files by lines" "$(listed 'largest files' | awk 'NR > 1 { print $2 }' | tr '\n' ' ')" \
  "unused.sqt unusedlib.sqt "

# ---- a thread that was made to give up the processor says in which function
SAQUT_LAB_MIN_WAIT=1 lab preempted.sqt -o report.txt
is "preempted: exit" "$code" 0
at_least "preempted waits are listed" "$(grep -c '  preempted, ' report.txt)" 3
is "each in its function" "$(grep '  preempted, ' report.txt | grep -vc ', crunch (preempted.sqt:4), ')" 0

echo "lab: $((checks - failures))/$checks checks passed"
[ "$failures" = 0 ]
