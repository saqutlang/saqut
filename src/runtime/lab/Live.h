// Pictures of the measures while the program runs (docs/research/lab-live.md): a thread of the
// lab's own writes one several times a second, each as a whole file put in place by a rename.
#pragma once

#include <string>

namespace saqut::rt::lab {

struct Session;

// Writes the first picture and starts the thread. False: `path` cannot be written (reported).
bool startLive(Session &session, const std::string &path);
// The last picture, marked as the end; the thread writes no more. Without pictures: nothing.
void endLive();

// The picture as one JSON object. Takes the session's lock and those of the shards, one by one;
// no thread of the program is stopped.
std::string liveSnapshot(Session &session, unsigned long long sequence, bool ended);

} // namespace saqut::rt::lab
