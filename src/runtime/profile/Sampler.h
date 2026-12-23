// The sampling of a profiled program (K-146): the buffer and the signal handler. Only the binary
// `saqut bench --profile` builds has it (libsaqutrt-profile.a); `saqut build` cannot switch it on.
#pragma once

#include <csignal>
#include <cstddef>

namespace saqut::rt::sampler {

// A real-time signal near the top, far from the ones programs usually listen to.
inline int profileSignal() { return SIGRTMAX - 2; }

// Makes the sample file and installs the handler; false: no samples are taken.
bool open(const char *path);
bool active();

// The stack of the calling OS thread, for samples taken outside a green thread.
void setOsStack(const void *low, size_t size);

void countThreadFailure();

// The action the program itself has set for the profile signal.
struct sigaction &programAction();

} // namespace saqut::rt::sampler
