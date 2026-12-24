// The raw mode of the terminal on standard input, and the one place that puts it back however the
// program ends (DECISIONS.md K-153): `atexit`, `endProcess` and a handler on every signal whose
// default action ends the process. SIGKILL cannot be caught.
#pragma once

#include <csignal>
#include <mutex>

namespace saqut::rt {

// 0, or why it failed: an `errno` value or `kErrorNotTerminal` (ffi.h). Turning on what is on and
// turning off what is off are not errors.
int setRawMode(bool on);

// Puts the saved setting back when raw mode is on. Async-signal-safe.
void restoreTerminal();

// Every `_exit` of the runtime goes through here: it runs no `atexit` function.
[[noreturn]] void endProcess(int code);

// Whoever changes how a signal is handled holds this lock.
std::mutex &signalHandlerLock();

// Under `signalHandlerLock`: puts the restoring handler on the fatal signals that are at their
// default. Does nothing in a program that never used raw mode. Called again by whoever puts a
// default back.
void guardTerminalSignals();

// True when `action` leaves the signal to its default, the restoring handler included.
bool isDefaultAction(const struct sigaction &action);

// What to install where SIG_DFL was meant: the restoring handler once raw mode was used.
void (*defaultSignalHandler())(int);

} // namespace saqut::rt
