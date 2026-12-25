// What a runtime frame has open while its thread may park: descriptors that have no number of
// their own yet (a socket that is connecting, the pipes of `exec`, a file that a pool thread is
// opening). A dead thread's frames are never unwound, so such a thing lives on the heap and is
// listed with the thread's resources (resources.h, DECISIONS.md K-162).
#pragma once

#include <cstdint>
#include <memory>

namespace saqut::rt {

struct Abandonable {
    virtual ~Abandonable() = default;
    // The thread died while it held this: give back what is open. No lock is held, and nothing
    // else of the frame runs again.
    virtual void abandon() = 0;
};

// Lists `held` until the end of the scope. Declare it after `held` owns something to lose, and let
// it end before the frame gives that away.
class AbandonGuard {
  public:
    explicit AbandonGuard(std::shared_ptr<Abandonable> held);
    ~AbandonGuard();
    AbandonGuard(const AbandonGuard &) = delete;
    AbandonGuard &operator=(const AbandonGuard &) = delete;

  private:
    int64_t id_;
};

} // namespace saqut::rt
