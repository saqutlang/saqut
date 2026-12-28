#!/bin/bash
# Compiler mutation sweep: SAQUT_COMPILER_MUTATE=N deliberately breaks one RC or type rule of src/compiler/.
# `saqut-tests sqt` (tests/sqt; saqut-tests is taken from the directory of the given saqut) must catch every one. The binary must be built with
# -DSAQUT_MUTATION_TESTS=ON (the normal binary has no switch).   usage: scripts/compiler_mutation.sh [path-to-saqut]
#  0 control (no mutation, 0 failures expected)
# RC mutations (docs/heavyir-ownership.md part b; the "rule" column names the ownership rule they break):
#  1 a borrowed value stored into a new local is not retained (rule 6, declaration)
#  2 a borrowed value assigned to a local is not retained (rule 6, assignment)
#  3 assignment does not release the old value (rule 11)
#  4 the end of a scope does not release its string locals (rule 7)
#  5 `break` does not release the loop-body locals (rule 8)
#  6 `return` of a borrowed value does not retain it (rule 9)
#  7 `return` does not release the locals (rule 12)
#  8 call: owned argument temporaries are not released (rule 5)
#  9 binary operators: owned operand temporaries are not released (rule 3 analogue)
# 10 an unused owned call result (expression statement) is not released (rule 5 family)
# 11 `continue` does not release the loop-body locals (rule 8)
# 12 assignment releases the old value BEFORE taking the new one (rule 11 order; `s = s` becomes use-after-free)
# 13 an assigned string parameter's local copy is not retained at entry (#332; over-release of the caller's value)
# 14 assigning an assigned parameter's copy releases the borrowed %parameter instead of the old value (#332)
# 15 an assigned string parameter's local copy is never released (#332; leak)
# 16 `declare` searches every scope again: shadowing is rejected (#332 step 2)
# 17 the emitter resolves a name to its OUTERMOST declaration (#332 step 2)
# 18 a string local that shadows an outer name is never released (#332 step 2; leak)
# 19 the checker gives the function body a scope of its own: `let p` may redeclare parameter p (#332)
# Type/semantic mutations:
# 20 integer literal range check is off          21 assignment to `const` is accepted
# 22 `&&` / `||` do not short-circuit             24 `x op= y` behaves like `x = y`
# 25 `<` is compiled as `<=`                      26 print(int) does not widen to i64 (verifier must reject)
# 27 main's return value is dropped (exit code 0) 28 the sign of a negative literal is lost
# `as` modes (#332 step 3, src/compiler/CastRules.cpp and emit/CastEmitter.cpp):
# 30 `as<floor>` and `as<ceil>` are swapped        31 a plain integer narrowing is checked (panics again)
# 32 `as<clamp>` behaves like `as<wrap>`            33 `as<round>` rounds halves toward zero
# 34 a plain double -> integer `as` rounds instead of truncating
# 35 `as<wrap>` widening from a signed source zero-extends instead of sign-extending (int -> long)
# 36 double -> integer does not saturate (out of range / NaN panics again)
# Arrays (#333, src/compiler/emit/ArrayEmitter.cpp, ForEachEmitter.cpp, check/LiteralExpressions.cpp, check/MemberChecker.cpp):
# 37 an array literal element of another type is accepted  38 a for-each variable of another type is accepted
# 39 rule 4: an overwritten element is not released (leak)
# 40 rule 1: an element passed to a call is not retained for the call (use-after-free, ASan)
# 41 rule 2: an element read before an operand with a call is not retained (use-after-free, ASan)
# 42 rule 10: an element of an owned temporary array is not retained before the array dies (ASan)
# 43 push borrows: a pushed borrowed value is not retained (double free)
# 44 a length change during for-each is not detected  45 a nested for-each does not restart at 0
# opt and control flow as a value (check/ValueFlow.cpp, emit/ChoiceEmitter.cpp):
# 46 T is not accepted where opt<T> is expected       47 a value `if` without `else` is not opt
# 48 `yield` leaves the branch locals alive (leak)
# 49 `x ?? y` does not retain a borrowed x value (double free, ASan)
# 50 a `return` inside a loop expression leaks the partial array
# Late initialization (check/LocalScopes.cpp, emit/StatementEmitter.cpp):
# 51 a late local read before it is assigned is accepted
# 52 a late local's slot is not reset at its declaration (a loop frees the old string twice)
# Structs (#315, check/TypeDeclarer.cpp, check/LiteralExpressions.cpp, emit/StructEmitter.cpp), the field side of the RC rules:
# 53 rule 4: an overwritten field is not released (leak)
# 54 rule 10: a field of an owned temporary struct is not retained before the struct dies (ASan)
# 55 rule 6: a struct literal does not retain a borrowed field value (double free)
# 56 a struct that contains itself is accepted         57 a missing field in a literal is accepted
# 58 rule 1: a field passed to a call is not retained for the call (ASan)
# 59 rule 2: a field read before an operand with a call is not retained (ASan)
# Result (check/SwitchAndResult.cpp, emit/ResultEmitter.cpp):
# 60 `?` is accepted in a function that does not return a Result
# 61 `?` never passes a failure up                    62 a failed owned Result leaks in `catch` / `??`
# 63 overloading: any candidate with the right argument count is taken (no exact match)
# Enums and switch (check/TypeDeclarer.cpp, check/SwitchAndResult.cpp, emit/SwitchEmitter.cpp):
# 64 a switch over an enum may miss members           65 `Color.from(n)` accepts every int
# 66 `case 2, 3:` tests only its first value
# Modules (check/ModuleDeclarer.cpp, emit/FunctionDeclarations.cpp, driver/ModuleLoader.cpp):
# 67 a private function or const can be imported      68 other files' HIR symbols get no prefix
# 69 every source location names the entry file            70 the same local name may be imported twice
# 71 the loader keys files by the path as written, not normalized (a file reached two ways loads twice)
# 72 a private struct or enum can be imported         73 a name a file imported itself is re-exported
# Variadic parameters (check/CallChecker.cpp, emit/CallEmitter.cpp):
# 74 `...array` may be mixed with other arguments      75 extra arguments are not checked (one target)
# 76 the packed argument array is never released       77 overloads: extra arguments match any type
# Lambdas (DECISIONS.md L-5):
# 78 a function-typed name is accepted as a plain value  79 a lambda may capture an unassigned late local
# 80 reads of a variable a lambda assigns are not marked shared (rules 1, 2 skipped for them)
# 81 assigning a captured variable does not retain a borrowed value (rule 6)
# 82 assigning a captured variable does not release the old value (rule 11)
# 83 a shared read is not taken at once (the $variable is read only where it is used)
# Classes (DECISIONS.md L-7.5-7.9):
# 84 an override may change the signature               85 a constructor may end with a field unassigned
# 86 `protected` acts like `private` (a subclass cannot reach it)   87 access levels are not checked
# 88 a constructor may read a field before assigning it   89 a class is not accepted where its interface is expected
# 90 the constructor result borrows from its dying locals (use-after-free)   91 virtual calls are direct
# Generics (DECISIONS.md L-7.7, 7.10):
# 92 a type argument may break its constraint (`Box<Pair>` with `T : Equatable`)
# 93 a worked-out type argument may break its constraint at a call   94 operators on T need no constraint
# 95 the same generic class with other type arguments is accepted (`Stack<int>` = `Stack<string>`)
# Module-level variables (DECISIONS.md K-72, L-11.3-11.5): the order and the use-before-initialization analysis
# 96 only the initializer's own reads are checked (calls are not followed)   97 a global may read itself
# 98 calls are not recorded for the analysis   99 only globals of the same file are checked
# 100 reads inside a lambda are lost   101 method calls are not followed
# 102 what a recursive function reads is not looked at   103 `main` is analysed like an initializer
# 104 a local that shadows a global counts as a read of the global   105 an imported or own const can be written
# 106 a file's globals run in reverse order   107 modules run in reverse dependency order
# 108 reassigning a reference global leaks the old value   109 a borrowed value is stored in a global without a retain
# 110 the globals are never released after main (leak)   111 the initializer function is never called
# 112 a global read is not retained before a call that may reassign it   113 top-level code is ignored silently
# 114 a module-level `let` without a value is accepted   115 a write to a global is not a use
# String for-each (DECISIONS.md K-76, src/compiler/emit/StringLoopEmitter.cpp; the decoder of 118 is in
# src/runtime/letters.cpp):
# 116 a 3-byte sequence is decoded with a 6-bit lead mask   117 a nested string for-each does not restart at 0
# 118 the 4-byte branch is skipped (a 4-byte lead is decoded as 3 bytes)   119 `s.bytes()` is accepted outside a for-each
# String conversions (DECISIONS.md L-3.10-3.13, K-76; src/runtime/rt.cpp, src/compiler/emit/StringEmitter.cpp, std/string.sqt):
# 120 string allocation keeps the old 1 byte zero tail (a short string copy reads past the block; ASan)
# 121 `s as byte[]` makes the array one byte short   122 a hexadecimal/binary text is limited like a signed value (ffffffff as int panics)
# 123 the one-letter string of a string for-each round is never released (leak)
# Standard library (DECISIONS.md K-78; src/compiler/check/StandardLibrary.cpp):
# 124 a hidden primitive can be called from any file   125 the `self` member form is accepted in any file
# 126 the conversion helpers are not marked always-inline (they stay calls once used often)
# 128 array header fields and array elements share one alias class (an element store may change the header again, so
#     the data pointer of an `as uint[]` fill loop is reloaded every round)
# Std members written in saQut (P7; std/array.sqt, src/compiler/emit/IntrinsicEmitter.cpp):
# 131 `array_pop` does not release the removed element (a string/struct array leaks)
# 132 `__panic` never panics: insert/removeAt/slice accept an index out of range
# 133 `__string_slice` copies one byte too few (split/trim/at/slice results are cut)
# 134 `__string_byte` reads the byte after the asked one (matching, trimming and letter walks shift)
# 135 every std function is compiled, also the ones no code can reach (compile time of every program)
# 136 a std member that takes a lambda is not inlined (the lambda stays an indirect call)
# 137 `bytes_copy` ignores its destination offset (every piece lands at 0: replace/join results are wrong)
# 138 the uninit rule accepts a destination offset that is not the constant 0 (a half fill)
# 139 the letter count is stored one too low (length, ASCII fast paths and indexOf are wrong)
# 140 a `??`/`else`/`catch`/value-if is not a block split (an operand before it is left in a dead block)
# 141 `array_push_reserved` does not count the element (std no longer uses it; only tests/hir/array_reserve.hir sees it)
# 142 a std panic keeps pointing into std/*.sqt (no hidden call-site parameters)
# 143 `<` of two strings is `<=` (equal strings are "smaller")
# 144 a string element of an array text is not quoted
# 145 a type member (`int.parse`) can also be called on a value
# 146 `bytes_find` gives an offset one too large (indexOf/split/replace cut at the wrong place)
# 147 `array_set_len` writes 0 (a filled map/slice/concat result stays empty)
# Cycle collector and weak references (docs/ADR.md ADR-1, ADR-5; T-A; src/runtime/cycles.cpp, weak.cpp, src/heavyir/CycleAnalysis.cpp):
# 148 release tests death on the whole counter word (a flag bit keeps an object alive or kills it)
# 149 a release of a type that may cycle never registers a candidate   150 the cycle analysis ignores subtypes
# 151 the cycle analysis ignores array elements   152 MarkGray removes no count from the edges it walks
# 153 ScanBlack does not give the counts back (live objects are collected)   154 the strings of collected objects are not released
# 155 the children of collected objects are released a second time   156 a dead buffered object is freed at once (dangling buffer entry)
# 157 a dying target does not null its weak boxes   158 a dying weak box leaves the HAS_WEAK bit on its target
# 159 no collection when the program ends
# Owned constructor parameters (K-111, src/compiler/emit/ParameterEmitter.cpp, emit/ObjectEmitter.cpp, emit/CountingEmitter.cpp):
# 166 the caller releases an owned argument after the call again (double release; ASan)
# 167 the callee never releases an owned parameter it did not store (leak)
# 168 the caller hands a borrowed argument to an owned parameter without its +1 (the callee's count is stolen; ASan)
# 169 a directly moved owned parameter is released at the end of the constructor although it was moved (double release; ASan)
# Cycle analysis (K-112, src/heavyir/CycleAnalysis.cpp):
# 170 no field_set counts as a write (every field edge is a construction edge)   171 array element edges are construction edges
# 172 only field_set of the entry file is scanned (writes in imported modules are missed)
# 173 the collector epoch never advances (a temporary borrow stays exempt from candidate registration)
# 180 the outer loop of a split for-each never polls; 181 a split for-each skips its last element; 182 no counted for is split
# 183 a split counted for drops its last iteration; 184 the outer loop of a split counted for never polls
# 186 the std loop exemption also applies to loops that call a lambda; 187 no std loop is exempt
# 189 `__foreach_index()` gives the index plus one
# 130 a generic std member (`T[]` receiver) is matched against every receiver type, not only arrays
# 127 the HeavyIR verifier does not check the first use of array_new_uninit / string_new_uninit (a read before the fill
#     is accepted; caught by `saqut-tests hir` tests/neg-hir/uninit_*, so the script runs the hir suite for it)
# Mutations 12, 40, 41, 42 and 52 are silent use-after-frees (since the isolate allocator reuses freed blocks at once, 52 too): it is only visible to AddressSanitizer, so it runs on a second binary built with
# -DSAQUT_ASAN=ON -DSAQUT_MUTATION_TESTS=ON (usage: scripts/compiler_mutation.sh [saqut] [asan-saqut]).
# Rules 1, 2, 4 and 10 of the ownership table are exercised with arrays (39-42); the field side comes with structs.
# Exit code: 1 if the control is not clean or any mutation is not caught.
# Thread boundary (K-120, K-121; check/ThreadChecker.cpp, Ownership.cpp, emit/TransferEmitter.cpp):
# 192 a class is sendable                        193 struct fields are not looked into for sendability
# 194 spawned code may use any global            195 a moved local may be used again
# 196 every expression counts as owned           197 borrowed values may be moved
# 198 the back edge of a loop is forgotten       199 `copy` hands over the original
# 200 a moved value is not checked at run time   201 the sender keeps its reference after a move
# 202 the argument box of `spawn` leaks
# 205 dead locals keep their references        206 `lock` never unlocks
# 207 a value may leave its `lock` block        208 a shared local stays writable
# S-2c (#321): sharing that is ready for several cores
# 211 a string that crosses a thread boundary is not copied      212 a handle's count never drops
# 213 the count of a frozen group never drops                    214 no cleanup after a panicked thread
# 215 the closure of shareable types stops one level early       216 no MOVED bit on a value that crosses
# 217 an orphaned page is never let go                           218 a page keeps its old partial owner
# 219 what is put into a protected value is not marked           220 nothing is copied on the way out
# 221 live channels and mutexes are not drained at the end       222 a waiter does not set the waiting bit
# 227 `send` lets go of the value only after the receiver can see it (4-worker runs)
# 228 a moved graph is checked before the sender's last release (it becomes a cycle candidate again)
# 740 the next holder of a contended mutex forgets the threads still waiting for it
# 741 the own queue of a worker that stops is forgotten    742 nothing is taken from another worker's queue
# 743 a worker with work of its own never looks at the sleepers or at the others
# 744 a group member is woken without the lock, the waker held a moment (a panic drops it meanwhile)
# 745 is no mutation: only the waker is held, for a test run of the fixed code
# 229 a callback thread does not inherit its birthplace         230 every thread is born at the first `spawn`
# 231 the panic line of a thread only with debug checking
# 232 the panic line is written in two pieces (4-worker runs)
# 233 an unsynchronized counter in `send` (a race in the runtime; only ThreadSanitizer sees it)
# 234 `print(int)` goes through `printf` without checking the stack: not in the list below, only
#     tests/sqt_cli.sh sees it (a hang)
# 235 the init of a class without a constructor keeps the call site of the body emitted before it
# 236 `shared` locals are not listed for the panic cleanup       237 a written local is not listed
# 238 a released local stays listed                              239 call temporaries are not listed
# 240 a call temporary stays listed after the call
# 241 a release build checks integer overflow                  242 `--debug` does not check it
# 243 a counted loop uses a chunk end that wrapped below the index
# 244 a std function that only reads a byte in place polls at its entry
# Early callback inlining (src/backend/CallbackInlining.cpp; tests/sqt/callback_inlin*.sqt):
# 245 the pass does nothing                              246 the call of the callback is not forced
# 247 a function that is given a callback is not forced  248 a recursive function is forced too
#     (245 also by tests/sqt/callback_inlined_*.sqt; 248 by callback_inlining_recursion.sqt)
# 249 a single round: a wrapped callback stays a call    250 no second round of simplification
# 251 forcing has no size budget (callback_inlining_budget.sqt)
# The descriptor watcher (src/runtime/watcher.cpp; tests/sqt/thread_watch_*.sqt):
# 370 a wait for the outside does not count: deadlock     371 a second waiter is not armed
# 372 a close leaves the waiters parked
# 374 a last input line without `\n` is lost (std/stdin.sqt; tests/stdin.sh)
# std os, sys, terminal, time, math (tests/sqt_cli.sh; tests/sqt/system_info, math_rounding):
# 380 env takes a name with `=`                 381 isTTY is always true
# 382 monotonicNanos reads the wall clock       383 round takes halves up
# 384 a later `--` is swallowed too
# literals and inference (tests/sqt/literal_context, error_literal_context):
# 385 one fitting overload gives no context     386 a wide `decimal` literal keeps the placeholder
# 387 `new Box(7)` infers nothing               388 a mixed array takes its first element's type
# processes (ffi 3; tests/sqt/process_*.sqt):
# 401 an argument with a zero byte is cut and the program runs
# 402 output still in the pipe when the child ends is lost
# 403 a child killed by a signal reports 0
# 405 pipe ends are inherited by other children
# 406 an empty output pipe is taken for its end
# 407 `kill` does nothing
# 408 a child nobody waits for stays a zombie
# 409 std structs have no methods
# 410 an array literal takes the first overload's parameter type
# 411 the runtime takes Ctrl-C from a program that listens (tests/process.sh)
# 412 a closed signal channel keeps swallowing the signal (tests/process.sh)
# Ownership across paths (src/compiler/Ownership*) and endless generics (InfiniteGenerics.cpp):
# 260 a join forgets the other path's lock          261 protected on one path counts as on both
# 262 the step of a `for` does not see `continue`   263 the loop analysis gives up after 8 rounds
# 264 the path around `catch` / `else` / `??` is forgotten
# 265 the name of a lock block takes another lock's value
# 266 what a lambda body does to outer variables is forgotten
# 267 a captured variable can be given away after a new value
# 268 endless generics pass                         269 calls give no edges to that check
# 270 a `yield` nested in a value `if` falls through (ownership)   271 the same in the liveness walk
# `ch.length` / `ch.capacity`:
# 272 `length` is not capped at the capacity        273 `capacity` gives the length
# 274 `length` of a closed channel is 0              275 a temporary channel read by a member leaks
# 276 `length` is read without the lock: not in the list below, only ThreadSanitizer sees it
# Editor checking and queries (src/language/, DECISIONS.md K-136), caught by saqut-language-tests
# (built next to the saqut binary):
# 280 a file with syntax errors is not type checked    281 follow-up errors of broken places stay
# 282 editor checking asks for `main`                  283 uses of locals are not recorded
# 284 completion shows the outermost of two shadowed names  285 private members are completed
# 286 a name is not found right behind its last letter  287 references do not start at the declaration
# Debugger engine (src/debugger/; 295 is in src/backend/LoweringFunction.cpp), caught by
# saqut-debugger-tests (built next to the saqut binary):
# 290 a removed breakpoint leaves its byte        291 another green thread ends a step
# 292 step over stops in a deeper call            293 the temporary sites of a step stay
# 294 the body of a function starts at its prologue  295 code joining branches keeps a line
# 296 no step past the site a thread stands on    297 a file with only globals takes no breakpoint
# 298 a looped thread list is followed            299 an ended session keeps its pipes
# 289 an empty opt shows a value
# The debug adapter (src/debugger/DebugAdapter*), caught by saqut-adapter-tests (built next to saqut):
# 300 it acts and reports before it answers          301 `terminated` is not sent after the end
# 302 `disconnect` leaves the program running         303 variable references name the wrong value
# 304 the stack of a previous stop is shown again
# Reading letters (src/runtime/letters.cpp):
# 700 a ready one letter string is born counted   701 the neighbour's ready string is handed out
# 702 a lone byte above 127 is taken for ASCII    703 word counting counts continuation bytes
# 704 word counting skips the word that starts the wanted letter
# 705 a short slice keeps the bytes of the source after it
# 706 an idle page of another size class is taken as it is (src/runtime/heap.cpp)
# 707 an idle page of the other block kind is taken as it is
# ThreadSanitizer checks (third argument, a TSan build with the switches): 233, 276, and 194 on
# tests/tsan/jit_race.sqt for the JIT code. Run when that binary exists.
# `dec` (K-138; src/heavyir, src/runtime/rt.cpp):
# 310 `+` and `-` are not checked                     311 `*` is not checked
# 312 a zero divisor of `/` `%` is not checked        313 `/` does not check that the quotient fits
# 314 `-MIN` is not checked                           315 ulong -> dec sign-extends
# 316 dec -> integer takes the low bits               317 f64 -> dec has no range check
# 318 f64 -> dec takes the exact binary value        319 `%` does not check for a zero divisor
# 320 dec values are compared as unsigned             321 a constant with 19 fraction digits is accepted
# 322 dec -> string keeps a trailing zero             323 string -> dec ignores what follows the number
# 324 bool / f32 convert to dec (verifier)
# 325-330, 333, 334 `decimal` in the language: see the comments where they act (tests/sqt)
# `decimal` in channel, mutex and atomic (docs/research/decimal-slots.md):
# 780 the exponent of a `decimal` literal is ignored   781 too many digits of an exponent literal pass
# 782 a `decimal` loses its fraction on the way into a channel / mutex box
# 784 an overflow of `atomic<decimal>` keeps the lock   785 it wraps instead of panicking
# 786 `compareExchange` compares only the low 64 bits   787 `sub` of `atomic<decimal>` adds
# 788 the debugger reads a `decimal` behind a mutex at the wrong offset (tests/debugger)
# 335 a dec value used after a later checked operation is lost
# 340 the `catch` of a `Result<void>` never sees the failure
# 341 a user file declares a function without a body
# 342 a blocking call runs on the worker itself (tests/hir/thread_blocking_call.hir)
# 343 readFile believes the size of stat          344 list does not sort
# 345 createFile takes an existing file           346 copyFile onto itself empties the file
# 347 a write to a closed pipe kills the process  348 exit does not write out what is buffered
# Completion of `import` statements (src/language/ImportPathCompletion.cpp, CursorContext.cpp), language tests:
# 420 members-only standard modules are listed      421 hidden entries are listed
# 422 a directory does not reopen the list           423 a file is offered to import itself
# 424 an unterminated string does not hold its end   425 the whole path is replaced
# 426 a directory doubles the `/` that follows       427 an import statement lists ordinary names
# 428 an imported name is offered again              429 any type is offered after `new`
# 430 a typed `"` or `/` lists names                 431 an import path has no definition
# The letter table of a string (src/runtime/letters.h; tests/sqt/string_letter_table.sqt):
# 450 every entry is one letter short             451 `string_new` leaves no room for it (ASan)
# 452 `double.parse` accepts a number that is too large (tests/sqt/std_double_parse.sqt)
# Automatic imports of the language server (tests/lsp/test_auto_import.py):
# 530 std members and privates are offered        531 no import for an unknown type
# 532 a private name gives no hint                533 the command line gives no hint
# 534 hidden and build folders are read           535 the editor's text of another file is ignored
# 536 a changed file is not read again            537 a written trailing comma is ignored
# 538 a list over lines is extended on one line   539 the new import goes above the comments
# 540 line ends are always LF                     541 an import of the same module is not extended
# 542 values are offered where a type stands      543 a name in scope is offered again
# 544 the path is the file name alone             545 imports sort among the names in scope
# 546 there is no quick fix                       547 the workspace folders are ignored
# Signature help (tests/lsp/test_signature_help.py):
# 548 an open call outlives its statement          549 commas of arrays and blocks count
# 550 commas between type arguments count          551 one overload only
# 552 `self` is shown as an argument               553 the first signature is always active
# 554 the outermost call is described
# Hints of reserved words and the ignored-Result warning (tests/cli.sh, tests/language/WarningTests.cpp):
# 570 a reserved word gets no hint             571 `check` does not warn
# 572 `ir`, `bench` and the debugger warn too  573 an ignored `Result<void>` is not reported
# 574 imported files' warnings are shown       575 warnings overrun the diagnostic limit
# 576 warnings come after every error          577 an ignored call in parentheses is not reported
# 578 `?` is suggested where it cannot be used
# The diagnostic limit and misplaced reserved words (cli.sh, frontendtest, language tests):
# 620 warnings keep their places at the limit   621 errors over the limit are not counted
# 622 a warning over the limit closes the sink  623 the editor takes a warning for a syntax error
# 624 a misplaced word "is not supported yet"   625 `weak Node` says `weak` is not supported
# Lambda return types of several words (frontend/ParserPrimary.cpp):
# 630 a return type is a single word          631 `>>` closes one level only
# 632 an array is not a return type           633 `channel<T>(n) {` is a lambda (frontendtest)
# Lambda return types of several words (frontend/ParserPrimary.cpp):
# 630 a return type is a single word          631 `>>` closes one level only
# 632 an array is not a return type           633 `channel<T>(n) {` is a lambda (frontendtest)
# Words of other languages (tests/cli.sh; 644: tests/lsp/test_auto_import.py):
# 640 `var x` gets no hint                  641 the type is asked for where the value shows it
# 642 `def f(a, b)` gets no hint            643 `func f()` gets no hint
# 644 a word gets no quick fix              645 `check` ignores the program's own files (cli.sh)
# 646 an unimported generic "takes no type arguments" (cli.sh)
# 647 a literal typed by an unknown type is reported a second time
# 648 `[1, 2].map(...)` needs a declaration again    649 any array literal types a receiver
# Small gaps (#349), tests/sqt unless said:
# 760 a converted value (`as byte[]`) is nobody's to give away   761 so is a loop's collected array
# 762 a converted value still counts as part of its lock        763 `>=` does not close type arguments
# 764 a NaN with its sign bit is written `-nan`                 765 the old `print` hint (tests/cli.sh)
# 766 the input of an ended child stays open                    767 a write after it says `closed`
# 768 no hover on the byte/string conversions (test_references.py, 769 and 770 too)
# 769 references do not look at the files that import           770 nor at the editor's text there
# 771 an `exec` array of literals has no type (tests/cli.sh)
# 772 an interrupted `build`/`bench` leaves its directory (tests/interrupt.py, 773 too)
# 773 an ignored signal ends the command again
# 774 a signal is not held back while the directory is made (tests/interrupt.py)
# std "math" and "random" (src/runtime/ffi_math.cpp, ffi_random.cpp; tests/sqt/math_*, random_*):
# 960 `atan2` swaps its arguments                    961 every run has the same seed (tests/sqt_cli.sh)
# 962 the methods of a std class are not roots of what is compiled (a crash of the compiler)
# 963 a large `secureBytes` answer is zeros
# usage: scripts/compiler_mutation.sh explain N   what mutation N breaks and which test catches it
explain=
if [ "${1:-}" = explain ]; then
  explain=${2:?usage: scripts/compiler_mutation.sh explain N}
  [[ $explain =~ ^[1-9][0-9]*$ ]] || { echo "explain: '$explain' is not a mutation number" >&2; exit 2; }
  set --
fi
SQ=${1:-build-mutation/saqut}
SQ_ASAN=${2:-build-asan-mutation/saqut}
SQ_TSAN=${3:-build-tsan-mutation/saqut}
# TCP (src/runtime/net_*.cpp, watcher.cpp; tests/sqt/net_*.sqt):
# 800 the watcher sleeps past its deadlines          801 an earlier deadline does not wake the watcher
# 802 a passed deadline looks like readiness         803 a freed id is used again
# 804 `close` keeps the descriptor                   805 a `write` stops after the first part
# 806 writers do not take turns                      807 `accept` on a closed listener is an error
# 808 no free descriptor is `accept`'s error (tests/net.py)
# 809 a closed peer kills the process (SIGPIPE)      810 "::" does not serve IPv4
# 811 an IPv4 peer keeps `::ffff:`                   812 `tcpConnect` ignores its timeout
# 813 only the first address of a name is tried      814 the name lookup ignores the timeout
# 815 children inherit sockets                       816 no `SO_REUSEADDR`
# 817 a failed `write` leaves the connection open    818 `read` takes `max` below 1
# 819 `--debug` does not report what is left open (tests/net.py)
# 820 the half close does nothing                    821 a port out of range is cut
# 822 the timeout bounds a whole `write`             823 a listener's id works as a connection
# 824 std struct members are not completed (language tests)
# 825 after a dropped writer the next one goes on in the middle of its bytes
# The command line (tests/cli.sh):
# 460 `check` never fails                            461 `build` writes the output in place
# 462 the output may overwrite a source file         463 a second file is dropped silently
# 464 `build` without -o makes up an output name     465 the executable uses the large code model
# 466 `ir --fn` shows one overload only              467 `ir` lists imported files too
# 468 `bench` counts a failed run                    469 `bench` shows what the program prints
# 470 `ir --asm` shows LLVM IR                       471 `exec` takes a lambda's `return` for the text's
# 472 `exec` drops the failure of a last call
# `saqut docs`:
# 480 a topic does not name the function of the same name   481 links keep their address
# 482 `<br />` stays in the text           483 a code block loses its file name
# 484 table columns are not aligned        485 `:::` boxes stay
# 486 a list item declares only its first name   487 names are case sensitive
# 488 `fs.` in `fs.readFile` is ignored    489 a long answer is printed in full
# 490 `docs` drops a flag silently         491 a table that does not fit is not stacked
# 492 `docs constant` does not find `Constants`
# 493 a long code span stays whole          494 a table column breaks code that fits the terminal
# 495 `saqut docs .` lists pages             496 a generic signature declares no name
# 590 what the block of an opened `Result` yields is not looked at   591 `f()?` is never owned
# The access level of a constructor (L-7.9; check/ObjectChecker.cpp, ClassDeclarations.cpp):
# 610 `new` does not look at it                        611 `super(...)` does not look at it
# 612 a `new Box(x)` with worked-out type arguments does not look at it
# 613 an unwritten level means private                 614 a constructor without `super(...)` is not checked
# 615 an implicit base constructor call is not checked
# 616 a field default is outside its class             617 every class is offered after `new`
# The link step and the installation of a package (tests/cli.sh):
# 500 an installed binary uses the paths of its build  501 a missing installation file is not named
# 502 the linker looks for its libraries in the system  503 libm is expected at a fixed path
# `bench --profile` (tests/profile.sh):
# 510 another command drops --profile silently       511 the frame pointers are not followed
# 512 the stack is not scanned for a foreign caller  513 only the first OS thread is sampled
# 514 checked decimal arithmetic is not marked       515 a single sampled run
# 516 only the outermost function of an inline chain 517 the standard library is not looked up
# 518 a standard library function is listed as the user's
# 520 the percents are cut off                       521 the list of functions is not cut off
# 522 shares are made up from too few samples        523 no line says that the shares are rough
# `let`/`const` without a written type (L-1.1; check/InferredType.cpp, InferredDeclarations.cpp):
# 600 `1e5` needs no type                              601 a parenthesized literal needs no type
# 602 `channel<T>(n)` needs no type                    603 a literal too large for int is accepted
# 604 any initializer gives the type                   605 the hint does not name the known type
# 606 globals are checked in source order, not after what they name
# 607 a cycle of globals that leaves a type unknown is silent
# 608 `null`, array and struct literals are checked without a context
# Array loop versioning (src/backend/ArrayLoopPlan.cpp, ArrayLoopVersioning.cpp):
# 720 the checks go without a proof                  721 an index equal to the length passes the proof
# 722 a negative first index passes the proof        723 writes and calls in the loop do not stop it
# 724 no loop is versioned                           725 the last iteration is left out of the proof
# 726 a falling index is taken for a rising one      727 `__sqrt` counts as a call (a poll in `math.sqrt`)
# Loop shapes (src/compiler/emit/CountedLoopShape.cpp, CountedLoopEmitter.cpp; scripts/array_loop_fuzz.py):
# 728 `<=` is split like `<`                          729 a counter is taken to never wrap (no poll left)
# 730 a call is let through under `.length`           731 `>=` is split like `>`
# 732 an inner loop is let through under `.length`    733 assigning the array is let through
# 735 a falling loop's last step is left out of the proof            (734 is unused)
# 736 --debug splits the new loop shapes too
# `http`, the parser (src/runtime/http_request_parser.cpp, http_head_check.cpp, http_target.cpp;
# saqut-tests http):
# 830 a second space in the request line passes       831 any protocol version passes
# 832 control bytes reach the path                    833 an encoded `..` reaches the path
# 834 two `Host` fields pass                          835 HTTP/1.1 needs no `Host`
# 836 any text is a host                              837 HTTP/1.0 may send `Transfer-Encoding`
# 838 a coding before `chunked` passes                839 a `Content-Length` above the limit passes
# 840 every expectation is `100-continue`             841 an HTTP/1.0 connection is kept
# 842 a chunked body has no limit                     843 chunk lines and trailers have no limit
# 844 any number of empty lines come first            845 bare LF and CR are left to llhttp
# 846 any number of header lines                      847 the request line has no limit
# 848 the header section has no limit
# `http`, the server (src/runtime/http_*.cpp; tests/http.py):
# 849 a closed connection stays counted               850 there is no connection limit
# 851 `close` leaves unfinished requests              852 `close` does not wake `accept`
# 853 a request has no reply time                     854 the close is one step
# 855 an idle connection has the time of a request    856 early bytes of the next request are lost
# 857 `100 Continue` is not sent                      858 every piece restarts the request time
# 859 any number is a status                          860 CR and LF pass into the response
# 861 a handler writes the framing fields             862 204 and 304 carry a body
# 863 the answer to HEAD carries the body             864 an exchange can be answered twice
# 865 a `close` connection is kept
# 866 a std module may not start threads of its own functions (ThreadChecker.cpp)
# 867 the library adds its `Date` although the handler gave one (http_response.cpp)
# `http`, client and streaming (tests/http.py):
# 986 any number of response header lines             987 the response head has no limit
# 988 chunk extensions of a response have no limit    989 a closed kept connection is used again
# 990 a request has no time limit                     991 a dead kept connection is not retried
# 992 `100 Continue` is not sent at the first `read`  994 more than the declared length is sent
# 995 an empty write ends a chunked body              996 a short body is taken for complete
# for-each over a class (DECISIONS.md K-161; check/ClassForEach.cpp, emit/ClassForEachEmitter.cpp):
# 868 a map is walked with one name               869 the loop variable's type is not checked
# 870 a walk over a class never polls             871 the walk's panic points into std
# 872 a private method serves the walk            873 `continue` leaves the walk
# The words kept for later (DECISIONS.md K-150; src/frontend/ReservedNames.cpp, ParserLaterWords.cpp):
# 880 one word of the list is an ordinary name     881 a reported name stays a reserved word
# 882 a member name after a dot is refused         883 the `catch` of a `try` is reported on its own
# 884 a bare name is told about the construct
# 895 the standard library's compiled functions are the user's   896 the sampling executable's
#     compilation is counted too
# std `fs` (#349), tests/sqt/fs_*:
# 940 the number of a closed `File` is used again   941 a write keeps what `readLine` read ahead
# 943 the lock of a `File` is not kept
# 945 a child process inherits an open file
# 946 `watch` drops an overflow without saying  947 `watch` reports the halves of a rename apart     942 writeFileAtomic loses the permissions
# 944 writeFileAtomic replaces a symbolic link instead of its target
# std os, sys, process (tests/sqt/os_*, process_*):
# 950 a timeout does not kill the group                   951 the given environment is ignored
# 952 the directory of `ProcessOptions` is ignored        953 an ended process still `isRunning`
# 954 `setEnv` does not reach children                    955 a `SIGCHLD` listener is replaced
# 956 a timeout looks like a kill                         957 `findProgram` accepts any file
# 958 the program is searched in the parent's `PATH`      959 `removeEnv` removes nothing
# well-formed letters the for-each decodes itself (StringLoopEmitter.cpp):
# 890 a continuation byte behind a 2-byte letter is not looked for
# 891 a surrogate is taken for a 3-byte letter
# Operands that leave early (emit/PendingValues.cpp; tests/sqt/early_exit_temporaries.sqt):
# 885 a waiting owned value is not listed (leak)     886 only `?` is seen as a way out (leak)
# 887 a consumed value stays listed (double release) 888 the new mutex waiting for its value leaks
# 889 a way out below a call is not seen (leak)
# 900 `read` drops what `readLine` left over      901 an ending program leaves the terminal raw
# 902 a fatal signal leaves the terminal raw      903 Ctrl-C stays a signal in raw mode
# 904 `setRaw` drops what was typed (TCSAFLUSH)   905 `setRaw(true)` twice saves the raw setting
# 906 an unsubscribed signal is not guarded again 907 `size` asks standard output only
# (terminal_mode.cpp, ffi_terminal.cpp, ffi_stdin.cpp; tests/terminal.py)
# Written type arguments, `name<T>(...)` (DECISIONS.md K-157; frontend/ParserTypeArguments.cpp, check/TypeArgumentCalls.cpp):
# 970 two comparisons are read as type arguments        971 the written types are not used
# 972 a wrong number of type arguments is accepted
# The bytes of std "serialize" (src/runtime/serialize.cpp):
# 973 a shared object is written again                 974 trailing bytes are accepted
# 1010 a length is not checked against the data         1011 any byte is a bool
# 1012 any number is an enum value                      1013 a reference may name an object of another type
# 1014 data written from another type is read
# std os, sys, process (tests/sqt/os_*, process_*):
# 950 a timeout does not kill the group                   951 the given environment is ignored
# 952 the directory of `ProcessOptions` is ignored        953 an ended process still `isRunning`
# 954 `setEnv` does not reach children                    955 a `SIGCHLD` listener is replaced
# 956 a timeout looks like a kill                         957 `findProgram` accepts any file
# 958 the program is searched in the parent's `PATH`      959 `removeEnv` removes nothing
# 965 a literal of an overloaded call: the other arguments do not count  966 the first
#     candidate types it (tests/sqt/overload_struct_literal*.sqt)
# 967 `print` takes a `toString` that gives no plain string (tests/sqt/error_print_values.sqt)
# 968 a `catch` / `else` statement keeps the value it drops (a leak)
# 969 a `yield` in such a statement leaves the branch locals alive (tests/sqt/catch_statement.sqt)
# Operands read before a block that assigns (tests/sqt/operand_order_blocks.sqt):
# 892 a borrowed one is not retained (use after free)   893 a variable is read at its use
# 894 an argument `spawn` moved may be assigned by a later argument (tests/sqt/error_move_assigned.sqt)
# The std bodies a program reaches (check/CheckStandard.cpp) and std symbols:
# 975 what `__element_text` shows is not checked (tests/sqt/std_lazy_element_text.sqt)
# 985 a std member and a helper of its name get one symbol (tests/sqt/string_more.sqt)
# `Map` / `Set` and the `Hashable` constraint (K-158):
# 980 a `double` is accepted as a key                981 a `Hashable` type parameter has no `==`
# 982 a string is hashed by its address, not bytes   983 the hash of a number differs between calls
# What `ir --why`, `run --perf` and `build --trace` show (tests/llvm_tools.sh):
# 920 the lines for --why bring frame pointers       921 std lines are shown by --why
# 922 the copies of a loop are not reconciled        923 LLVM's raw words
# 924 a message is repeated                          925 each loop copy keeps its own line
# 926 the perf map holds symbol names                927 the perf map overwrites an existing file
# 928 `ir --why --fn` does not narrow                929 the flags are accepted by any command
# 930 a pass counts the passes it runs               931 colors into a pipe
# 932 a long name is not cut                         933 the trace lists are not cut
# 934 the trace rows are not sorted                  935 std functions get a file and line
# 936 `--why` names the standard library's helpers
# 1003 a std struct does not take its handle along   1004 a moved handle stays the sender's
# 1005 a received handle is nobody's   1006 a normal end of a thread closes too
# 1007 the oldest handle is closed first (tests/net.py)   1008 a panic closes nothing
# 1009 a dead handler sends no 500 (tests/http.py)
# 1015 a change in `Map.forEach` points into std   1016 `keys()` is always offered (tests/cli.sh)
# 1017 a wide literal under `as` is an `int`   1018 `as double` reads it as `long` only
# 1000 `toString` of an enum gives the first member's name   1001 a missing opt writes nothing
#     (tests/sqt/enum_opt_text.sqt)
# 1002 `long` is not preferred over `ulong` for a literal too large for `int`
# Warnings of `build`, trailing commas (K-165; tests/cli.sh):
# 1436 `run` warns again (K-195)  1020 `build` does not warn
# 1021 a doubled or lone comma is accepted
# What is open before a std struct holds it (K-162; tests/sqt/res_open_*.sqt):
# 1022 an opened handle is listed only by std   1023 an unfinished call lists nothing
# 1024 a late open job keeps its file
# 1025 an abandoned `exec` forgets its time limit (tests/sqt/res_exec_timeout.sqt)
# 1026 a response being written is not held (tests/sqt/res_reply_panic.sqt)
# The path and cause of an Error (K-169; tests/sqt/errorinfo_*.sqt):
# 1040 a wrapping Error forgets what it wraps   1041 a path grows without a limit
# 1042 a `?` writes into the Error it was given  1043 a `?` leaves no place on the path
# 1044 every failure of the system is `Other`
# Listed empty pages of the page heap (tests/runner/HeapTests.cpp):
# 1060 every empty page leaves its list   1061 `heapAdopt` moves empty pages too
# 1062 a reused page stays counted as listed
# 1110 an `atomic<decimal>` overflow points into std/sync.sqt
# 1111 the debugger shows the `stack` of an Error as a structure (tests/dap)
# 1112 `ir --why` leaves a reason in LLVM's words (tests/llvm_tools.sh)
# 1114 a heading over a signature names nothing   1115 an entry of `saqut docs` runs to the end
# 1116 a mutex has the members of its std class   1117 `__Mutex` and its like can be imported
# 1118 completion offers them                     1119 signature help shows them
# 1120 hover shows them
# 1121 `read` without streamBodies keeps the error type of an earlier call
# `build --cpu` (tests/cpu.sh; 1029: saqut-cpu-tests, 1030: tests/cli.sh): 1027 `build` without --cpu builds for this computer   1028 no start-up check
# 1029 the system's register support is not looked at   1030 `run` drops --cpu silently
# `extern` (tests/ffi.sh; 1126: tests/std_c.sh): 1070-1075, 1080-1101, 1122-1126, 1128-1130; each is described where it is in src/
# `saqut lab` (tests/lab.sh): 1131-1169, 1181-1186, 1197-1200; each is described where it is in src/
# `check`: warnings about code that does nothing (tests/check.sh 1261-1268, tests/lsp 1269) and
# LLVM's notes about loops (1271, 1273, 1274, 1276-1279, 1374, 1375); `lint` (tests/lint.sh 1281-1289,
# 1371-1373)
# `bench --profile` on short programs (tests/profile.sh): 1191-1196
# 1171 a stack overflow of `main` names a made-up place   1172 the same for a thread (tests/cli.sh)
# 1173 the debugger shows the `type` of an Error as a number (tests/dap)
# 1174 `saqut docs error` shows a member before the page `errors` (tests/docs.sh)
# 1175 a panic of a `Random` method points into std   1176 a `Random` method with a site in a table
# 1177 `check` asks for `main`   1178 `check` hides the warnings of imported files
# 1179 warnings of two files at one position become one (1177-1179: tests/cli.sh)
# Hover of a type (tests/lsp): 1187 the last value of an enum is lost   1188 the body of a method is
# shown   1189 the private members of a standard class are shown
# 1190 the hint for an ignored `Result` asks for `yield` (saqut-language-tests)
# `static` members (tests/sqt/*static*): 1290 `this` in a static member   1291 a static function
# shares its name with an object member   1292 a local does not hide the class   1293 a private
# static is reachable
# `defer` (tests/sqt/*defer*): 1331 `return` leaves a body   1332 `?` leaves a body
# 1333 a panic does not know of a body   1334 a finished body stays listed
# 1336 bodies run in the order written   1337 a stack overflow runs them
# 1338 a panic runs none   1339 a panic in a body runs it again   1340 a waiting body has no limit
# 1341 what a `defer` reads can be given away   1342 ... and is taken at its last written use
# 1343 `saqut fmt` glues `share` to `[` (tests/format)
# opt narrowing (K-194, check/NullFacts.cpp; tests/sqt/narrow*): 1440 `||` read like `&&`
# 1441 any assigned value narrows  1442 facts survive a loop  1443 an early exit gives no fact
# 1444 a `break` is forgotten  1445 a lambda keeps every fact  1446 a lambda's writes are ignored
# 1447 an initializer does not narrow  1448 an unwrapped read is not retained
# 1449 hover shows the opt (tests/lsp/test_lsp.py)
# buffer (K-198): 1454 `.copy` is refused after a dot  1455 std cannot declare `copy`
# 1456 a byte copy ignores its target offset  1457 a float is read as the number of its bits
# 1450 `x += 1` forgets the fact in a loop  1451 a call does not try the narrowed value
# `saqut fmt` (tests/format): 1231 every one-line body keeps its line   1232 no space before `:`
# 1233 no alignment behind `=`   1234 blank lines are dropped   1235 long lines stay
# 1236 the last token is lost (the self check refuses)   1237 hidden folders are entered
# 1238 a write protected file is replaced   1239 an unchanged file is rewritten
# 1240 the written breaks of a long filled list stay   1241 lines break at the last operator
# 1242 a comment alone in a block stays behind `{`   1243 no blank in `in [`
MUTATIONS="$(seq 0 19) 20 21 22 24 25 26 27 28 30 31 32 33 34 35 36 $(seq 37 128) $(seq 130 159) 163 165 166 167 168 169 170 171 172 173 180 181 182 183 184 186 187 189 $(seq 192 202) $(seq 205 208) $(seq 211 222) 227 228 $(seq 229 232) $(seq 235 251) $(seq 260 275) $(seq 280 287) $(seq 289 299) $(seq 300 304) $(seq 340 348) $(seq 370 372) 374 450 451 452 $(seq 380 388) $(seq 420 431) 401 402 403 $(seq 405 412) $(seq 460 472) $(seq 500 503) $(seq 510 518) $(seq 520 523) $(seq 530 554) 590 591 $(seq 600 608) $(seq 570 578) $(seq 620 625) $(seq 610 617) $(seq 630 633) $(seq 640 649) $(seq 760 774) $(seq 310 330) $(seq 333 335) 780 781 782 $(seq 784 788) $(seq 700 707) $(seq 720 733) 735 736 $(seq 740 744) $(seq 800 825) $(seq 880 884) 895 896 890 891 $(seq 885 889) $(seq 900 907) $(seq 960 963) $(seq 970 974) $(seq 1010 1014) $(seq 950 959) 965 966 967 968 969 940 941 942 943 944 945 946 947 892 893 894 $(seq 980 983) 975 985 $(seq 986 992) $(seq 994 996) $(seq 830 873) 1000 1001 1002 $(seq 1003 1009) $(seq 1015 1018) $(seq 1020 1026) $(seq 1040 1044) $(seq 1060 1062) $(seq 480 496) 1110 1111 1112 1114 1115 $(seq 1116 1120) 1121 $(seq 920 936) $(seq 1027 1030) $(seq 1070 1075) $(seq 1080 1101) $(seq 1122 1126) $(seq 1128 1130) $(seq 1131 1169) $(seq 1181 1186) $(seq 1171 1179) 1187 1188 1189 $(seq 1190 1200) $(seq 1231 1243)" # 129 was never defined
# one line for each later group: branches that add mutations then merge cleanly
MUTATIONS+=" $(seq 1290 1293)"
MUTATIONS+=" $(seq 1261 1269) 1271 1273 1274 1276 1277 1279 $(seq 1281 1289) $(seq 1371 1375)"
MUTATIONS+=" $(seq 1331 1334) $(seq 1336 1343)"
MUTATIONS+=" 1431 1432 1433 1434 1435 1436 1437 1438 1439 1453"
MUTATIONS+=" $(seq 1440 1451)"
MUTATIONS+=" $(seq 1376 1381)"
# HTTPS server (tests/https_server.py, ctest https-server): 1382 ALPN, 1383 a cut off response,
# 1384 close_notify, 1385 setCertificate
MUTATIONS+=" 1382 1383 1384 1385"
MUTATIONS+=" $(seq 1454 1457)"
# 1386 a thread with nobody ready keeps its worker while a sleeper is due (tests/sqt)
MUTATIONS+=" 1386"
# 1387 a `defer` leaves the null facts of the block standing   1388 ... at a `break`
# 1389 a `defer` waits for the lock its own panicking thread holds (all three: tests/sqt)
MUTATIONS+=" 1387 1388 1389"
# 1390 an idle program keeps its output in the buffer (tests/cli.sh)
MUTATIONS+=" 1390"
# SHARD=i/n runs every n-th mutation starting at the i-th (1-based); the control runs in each shard.
SHARD=${SHARD:-1/1}
[ -z "${ONLY:-}" ] || MUTATIONS=$ONLY # ONLY="0 2": just these
# explain N: print the description; the loop below then prints the test it would run, and stops
if [ -n "$explain" ]; then
  [ -z "${ONLY:-}" ] || { echo "explain: unset ONLY" >&2; exit 2; }
  tsan_only=
  if [[ " $(echo $MUTATIONS) " != *" $explain "* ]]; then
    case $explain in
      194|233|276) tsan_only=yes ;;
      *) echo "explain: mutation $explain is not in the list of this script" >&2; exit 2 ;;
    esac
  fi
  # the entry of the header list (and its indented continuation lines); two entries may share a line
  awk -v n="$explain" '
    !/^#/ { entry = 0; next }
    $0 ~ ("(^# *|  |: )" n " ") { print; entry = 1; next }
    entry && /^#     / { print; next }
    { entry = 0 }' "$0"
  if [ -n "$tsan_only" ]; then
    echo "caught by: a ThreadSanitizer build only, see the TSan loop at the end of this script"
    exit 0
  fi
  MUTATIONS=$explain SHARD=1/1
fi
# A process of a run that holds more than this is killed alone; the suite goes on and reports it.
memory_limit_kb=$((${MUTATION_MEMORY_MB:-6144} * 1024))
status=0
position=0
# The suite's output goes to a file of limited size, and the suite is the first to die when memory
# runs out. Mutations 24 and 216 make programs allocate without end (216: a process of several GB):
# their address space is limited.
# Every run has a session of its own: what a run leaves behind (a grandchild that outlived the
# timeout, a traced process) is killed and waited for, or it takes the memory of the next mutations.
tmp=$(mktemp -d)
out=$tmp/out
mkfifo "$tmp/pipe"
session=
end_session() { # kills what is left of the current run and waits until it is gone
  [ -n "$session" ] || return 0
  local left
  left=$(ps -o stat=,comm= -s "$session" | awk '$1 !~ /^Z/ { print $2 }' | sort | uniq -c | tr -s ' \n' ' ')
  [ -z "$left" ] || echo "    killed leftover processes:$left"
  for _ in $(seq 300); do
    pkill -KILL -s "$session" 2>/dev/null
    # a zombie holds no memory
    ps -o stat= -s "$session" | grep -q '^[^Z]' || { session=; return 0; }
    sleep 0.1
  done
  echo "ERROR: processes of session $session survive SIGKILL"
  status=1
  session=
}
trap 'end_session; rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM
watch_memory() { # session; a mutation can turn a loop into an endless allocation
  local pid rss command
  while sleep 0.2; do
    while read -r pid rss command; do
      [ "${rss:-0}" -gt "$memory_limit_kb" ] || continue
      kill -KILL "$pid" 2>/dev/null &&
        echo "    memory limit: killed at $((rss / 1024)) MB: $command" | cut -c1-200
    done < <(ps -o pid=,rss=,args= -s "$1")
  done
}
run_isolated() { # address space limit in KiB or "", timeout in seconds, command...
  local memory=$1 rc
  shift
  head -c 67108864 <"$tmp/pipe" >"$out" &
  local reader=$!
  (
    echo 1000 >/proc/self/oom_score_adj
    [ -z "$memory" ] || ulimit -v "$memory"
    exec setsid timeout "$@"
  ) >"$tmp/pipe" 2>&1 &
  session=$!
  watch_memory "$session" &
  local watcher=$!
  wait "$session" 2>/dev/null # without the job message of an aborted run
  rc=$?
  kill "$watcher" 2>/dev/null
  wait "$watcher" 2>/dev/null
  end_session
  wait "$reader"
  return $rc
}
run_suite() { # mutation, binary, suite, part of the suite
  local memory=
  case $1 in 24) memory=2000000 ;; 216) memory=3000000 ;; esac
  run_isolated "$memory" 900 env SAQUT_COMPILER_MUTATE="$1" "$2" ${3:+"$3"} ${4:+"$4"}
}
for n in $MUTATIONS; do
  if [ "$n" != 0 ]; then
    position=$((position + 1))
    [ $((position % ${SHARD#*/} + 1)) = "${SHARD%/*}" ] || continue
  fi
  binary="$SQ"
  case $n in 12|40|41|42|49|52|54|58|59|109|112|120|152|153|154|155|156|157|158|166|168|169|173|451) binary="$SQ_ASAN" ;; esac
  saqut=$binary # programs run with it; the suites are in saqut-tests next to it
  suite=sqt
  label='sqt tests'
  marker='\[FAIL\]'
  # the editor rules: their own test binary, built next to saqut
  case $n in 28[0-7]|42[0-9]|43[01]) binary="$(dirname "$SQ")/saqut-language-tests"; suite=; label='language tests'; marker=': failed: ' ;; esac
  case $n in 57[3-8]) binary="$(dirname "$SQ")/saqut-language-tests"; suite=; label='language tests'; marker=': failed: ' ;; esac
  case $n in 1190) binary="$(dirname "$SQ")/saqut-language-tests"; suite=; label='language tests'; marker=': failed: ' ;; esac
  case $n in 824) binary="$(dirname "$SQ")/saqut-language-tests"; suite=; label='language tests'; marker=': failed: ' ;; esac
  case $n in 617|623) binary="$(dirname "$SQ")/saqut-language-tests"; suite=; label='language tests'; marker=': failed: ' ;; esac
  case $n in 62[1245]|633|88[0-4]) binary="$(dirname "$SQ")/frontendtest"; suite=; label='frontend tests' ;; esac
  case $n in 30[0-4]) binary="$(dirname "$SQ")/saqut-adapter-tests"; suite=; label='debug adapter checks'; marker='\[FAIL\]' ;; esac
  case $n in 289|29[0-9]|736|788) binary="$(dirname "$SQ")/saqut-debugger-tests"; suite=; label='debugger tests' ;; esac
  case $n in 127|138|141) suite=hir; label='hir tests' ;; esac # a verifier rule: only tests/neg-hir sees it
  case $n in 31[0-9]|32[0-4]|335) suite=hir; label='hir tests' ;; esac # `dec`: only tests/hir and tests/neg-hir
  case $n in 342) suite=hir; label='hir tests' ;; esac # the blocking pool
  case $n in 217|218|706|707) suite=all; label='heap tests' ;; esac # the page heap: only the C++ heap tests see it
  case $n in 106[0-2]) suite=heap; label='heap tests' ;; esac
  case $n in 83[0-9]|84[0-8]) suite=http; label='^http parser tests' ;; esac
  [ -z "$suite" ] || binary="$(dirname "$saqut")/saqut-tests"
  # input over a real descriptor: the shell tests, run with the same saqut
  case $n in
    374) binary="$(dirname "$0")/../tests/stdin.sh"; suite=$saqut; label='stdin tests' ;;
    380|381|384|961) binary="$(dirname "$0")/../tests/sqt_cli.sh"; suite=$saqut; label='sqt-cli tests' ;;
    46[0-9]|47[0-2]|605) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    48[0-9]|49[0-6]|111[45]) binary="$(dirname "$0")/../tests/docs.sh"; suite=$saqut; label='docs tests' ;;
    50[0-3]) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    51[0-8]|52[0-3]|89[56]|119[1-6]) binary="$(dirname "$0")/../tests/profile.sh"; suite=$saqut; label='profile: ' ;;
    92[0-9]|93[0-6]|1112) binary="$(dirname "$0")/../tests/llvm_tools.sh"; suite=$saqut; label='llvm tools: ' ;;
    102[01]|1436) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    1016) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    620|1390) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    64[0-356]) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    644) binary="$(dirname "$0")/../tests/lsp/test_auto_import.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    57[0-2]) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    849|85[0-9]|86[0-57]|98[6-9]|99[0-24-6]|1009) binary="$(dirname "$0")/../tests/http.py"; suite=$saqut; label='^http tests' ;;
    808|819|1007) binary="$(dirname "$0")/../tests/net.py"; suite=$saqut; label='^net tests' ;;
    90[0-7]) binary="$(dirname "$0")/../tests/terminal.py"; suite=$saqut; label='^terminal tests' ;;
    1126) binary="$(dirname "$0")/../tests/std_c.sh"; suite=$saqut; label='^std-c: ' ;;
    107[0-5]|108[0-9]|109[0-9]|110[01]|112[2-589]|1130) binary="$(dirname "$0")/../tests/ffi.sh"; suite=$saqut; label='^ffi: ' ;;
    113[1-9]|11[456][0-9]|118[1-6]|119[7-9]|1200) binary="$(dirname "$0")/../tests/lab.sh"; suite=$saqut; label='^lab: ' ;;
    102[78]) binary="$(dirname "$0")/../tests/cpu.sh"; suite=$saqut; label='^cpu: .* checks' ;;
    1029) binary="$(dirname "$saqut")/saqut-cpu-tests"; suite=; label='^cpu-features: ' ;;
    1030) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    411|412) binary="$(dirname "$0")/../tests/process.sh"; suite=$saqut; label='process' ;;
    53[0-9]|54[0-7]) binary="$(dirname "$0")/../tests/lsp/test_auto_import.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    765|771) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    768|769|770) binary="$(dirname "$0")/../tests/lsp/test_references.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    77[2-4]) binary="$(dirname "$0")/../tests/interrupt.py"; suite=$saqut; label='^interrupt tests' ;;
    1111|1173) binary="$(dirname "$0")/../tests/dap/test_dap.py"; suite=$saqut; label='dap tests'; marker='^FAIL' ;;
    117[12789]) binary="$(dirname "$0")/../tests/cli.sh"; suite=$saqut; label='cli tests' ;;
    1174) binary="$(dirname "$0")/../tests/docs.sh"; suite=$saqut; label='^docs tests' ;;
    1118|1120|118[789]) binary="$(dirname "$0")/../tests/lsp/test_lsp.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    123[1-9]|124[0-3]|1343) binary="$(dirname "$0")/../tests/format/test_format.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    137[6-9]|138[01]) binary="$(dirname "$0")/../tests/https.py"; suite=$saqut; label='^https tests: [0-9]' ;;
    138[2-5]) binary="$(dirname "$0")/../tests/https_server.py"; suite=$saqut; label='^https server tests: [0-9]' ;;
    127[1346-9]|137[45]|126[1-8]) binary="$(dirname "$0")/../tests/check.sh"; suite=$saqut; label='^check: ' ;;
    128[1-9]|137[1-3]) binary="$(dirname "$0")/../tests/lint.sh"; suite=$saqut; label='^lint: ' ;;
    1269) binary="$(dirname "$0")/../tests/lsp/test_lsp.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    143[1-57]) binary="$(dirname "$0")/../tests/lsp/test_lsp.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    1449) binary="$(dirname "$0")/../tests/lsp/test_lsp.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    1453) binary="$(dirname "$0")/../tests/lsp/test_signature_help.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    1119) binary="$(dirname "$0")/../tests/lsp/test_signature_help.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
    54[89]|55[0-4]) binary="$(dirname "$0")/../tests/lsp/test_signature_help.py"; suite=$saqut; label='^Ran [0-9]'; marker='^FAIL:\|^ERROR:' ;;
  esac
  # The whole of http.py tries the client and the streaming server only as built programs, whose
  # runtime has no mutations; these parts go through `run`.
  part=
  case $n in 98[6-9]|99[01]) part=client ;; 992|99[4-6]) part=stream ;; esac
  if [ -n "$explain" ]; then
    echo "caught by: SAQUT_COMPILER_MUTATE=$n $binary${suite:+ $suite}${part:+ $part}"
    case $n in 228) echo "  and, if the suite stays green: tests/sqt/thread_move_cyclic_type.sqt with 2 workers, 20 times" ;; esac
    case $n in 194|233|276) echo "  only a ThreadSanitizer build sees it: see the TSan loop at the end of this script" ;; esac
    echo "run it:    ONLY=\"0 $n\" scripts/compiler_mutation.sh build-mutation/saqut build-asan-mutation/saqut"
    exit 0
  fi
  # a missing binary would look like a crash, and a crash counts as caught
  missing=
  for needed in "$saqut" "$binary"; do [ -x "$needed" ] || missing=$needed; done
  if [ -n "$missing" ]; then echo "ERROR: mutation $n was not run: no $missing"; status=1; continue; fi
  run_suite "$n" "$binary" "$suite" "$part"
  fails=$(grep -a -c "$marker" "$out")
  summary=$(grep -a -m1 "$label" "$out" | cut -c1-60)
  if [ -z "$summary" ]; then summary="CRASHED (process died or timed out)"; [ "$fails" = 0 ] && fails=1; fi
  cp "$out" "$tmp/suite"
  race= # a data race: whether the suite meets it depends on timing, two workers meet it best
  case $n in 228) race=tests/sqt/thread_move_cyclic_type.sqt ;; esac
  if [ -n "$race" ] && [ "$fails" = 0 ]; then
    for _ in $(seq 20); do
      run_isolated "" 60 env SAQUT_COMPILER_MUTATE=$n SAQUT_WORKERS=2 "$saqut" "$race" && continue
      fails=1
      summary="caught by $race with 2 workers"
      break
    done
  fi
  echo "COMPILER-MUT $n: $fails failed | $summary"
  grep -a '\[FAIL\] sqt:' "$tmp/suite" | sed 's/^ *\[FAIL\] sqt: //' | cut -d: -f1 | awk '!seen[$0]++' | head -3 | sed 's/^/    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "ERROR: the control (no mutation) is not clean"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "ERROR: mutation $n WAS NOT CAUGHT"; status=1; fi
done
if [ -x "$SQ_TSAN" ]; then
  # mutation, program; 0 is the control: the same program without a report
  for check in "0 tests/stress/messages.sqt" "233 tests/stress/messages.sqt" "0 tests/sqt/thread_channel_length_many.sqt" "276 tests/sqt/thread_channel_length_many.sqt" "194 tests/tsan/jit_race.sqt"; do
    read -r n program <<< "$check"
    run_isolated "" 900 env SAQUT_COMPILER_MUTATE=$n SAQUT_WORKERS=4 "$SQ_TSAN" "$program"
    reports=$(grep -a -c 'WARNING: ThreadSanitizer' "$out")
    echo "TSAN-MUT $n: $reports reports ($program)"
    if [ "$n" = 0 ] && [ "$reports" != 0 ]; then echo "ERROR: the control has reports"; status=1; fi
    if [ "$n" != 0 ] && [ "$reports" = 0 ]; then echo "ERROR: mutation $n WAS NOT CAUGHT"; status=1; fi
  done
else
  echo "TSan checks skipped: no $SQ_TSAN"
fi
exit $status
