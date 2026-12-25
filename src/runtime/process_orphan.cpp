// The table of process_orphan.h. Both actions run on the watcher's one thread, and only
// `childGone` reaps: while an entry is there the child is not reaped, so neither its number nor
// that of its group can belong to anybody else.
#include "runtime/process_orphan.h"

#include "runtime/process.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <csignal>
#include <mutex>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <unordered_map>

namespace saqut::rt {

namespace {

struct Orphan {
    pid_t pid;
    int pidfd;
    bool ownGroup;
    uint64_t timer; // 0: no time limit
};

struct Orphans {
    std::mutex lock;
    std::unordered_map<int64_t, Orphan> byId;
    int64_t last = 0;
};
Orphans &orphans() { // never destroyed, like the other tables
    static Orphans *instance = new Orphans();
    return *instance;
}

void childGone(int64_t id) {
    std::lock_guard<std::mutex> lock(orphans().lock);
    auto found = orphans().byId.find(id);
    if (found == orphans().byId.end())
        return;
    reapChild(found->second.pid);
    close(found->second.pidfd);
    if (found->second.timer != 0)
        cancelScheduled(found->second.timer);
    orphans().byId.erase(found);
}

void timeIsUpForOrphan(int64_t id) {
    std::lock_guard<std::mutex> lock(orphans().lock);
    auto found = orphans().byId.find(id);
    if (found == orphans().byId.end())
        return;
    const Orphan &child = found->second;
    siginfo_t info{};
    // one that ended in time keeps what it started, as when `exec` sees it end
    // (P_PID, not P_PIDFD, which glibc before 2.36 lacks: not reaped yet, so the number is this child)
    if (waitid(P_PID, static_cast<id_t>(child.pid), &info, WEXITED | WNOHANG | WNOWAIT) != 0 ||
        info.si_pid != 0)
        return;
    if (child.ownGroup)
        kill(-child.pid, SIGKILL);
    syscall(SYS_pidfd_send_signal, child.pidfd, SIGKILL, nullptr, 0);
}

} // namespace

void orphanChild(pid_t pid, int pidfd, bool ownGroup, int64_t deadline) {
    std::lock_guard<std::mutex> lock(orphans().lock); // the actions wait until the entry is whole
    int64_t id = ++orphans().last;
    if (!watchOnce(pidfd, childGone, id)) {
        close(pidfd);
        return;
    }
    Orphan &child = orphans().byId[id];
    child = {pid, pidfd, ownGroup, 0};
    // mutation 1025: the time limit of an abandoned `exec` is forgotten
    if (deadline != kNoDeadline && compilerMutation() != 1025)
        child.timer = scheduleAt(deadline, timeIsUpForOrphan, id);
}

} // namespace saqut::rt
