// The blocking call pool (DECISIONS.md K-107): a few OS threads that run calls which would block a
// worker. A green thread hands a job over and parks; the pool thread runs it and unparks the thread.
//  - A job never panics and never allocates saQut objects: it works on C++ memory it owns. The green
//    thread copies what it needs in before and builds the results after.
//  - The job is shared by both sides: a parked thread can be dropped (a panic in its callback
//    group), and the pool must still have somewhere to write.
#pragma once

#include <memory>

namespace saqut::rt {

struct BlockingJob {
    virtual ~BlockingJob() = default;
    virtual void run() = 0; // on a pool thread
};

// Runs `job` on the pool; the calling green thread is parked until it has finished.
void runBlocking(const std::shared_ptr<BlockingJob> &job);

} // namespace saqut::rt
