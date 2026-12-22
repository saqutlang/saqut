// The stdout and stderr pipes of the debuggee: a thread posts what arrives as events; `drain`
// takes what is already in the pipes, so that output printed before a stop is delivered before it.
#pragma once

#include "debugger/EventQueue.h"

#include <mutex>
#include <string>
#include <thread>

namespace saqut::debugger {

class ChildOutput {
  public:
    ~ChildOutput();

    // Takes over the two read ends.
    void start(EventQueue &queue, int outputDescriptor, int errorDescriptor);
    void drain();
    // Everything is read (the writers are gone) and the thread has ended.
    void finish();

  private:
    struct Stream {
        int descriptor = -1;
        std::string partial; // the start of a UTF-8 sequence cut by a read
    };
    void run();
    void read(Stream &stream, bool isError);
    void flushPartial(Stream &stream, bool isError);

    EventQueue *queue_ = nullptr;
    std::mutex lock_; // guards the streams: one reader at a time keeps the order
    Stream streams_[2];
    int wake_[2] = {-1, -1};
    std::thread thread_;
};

} // namespace saqut::debugger
