// Remote reads of runtime structures (RemoteRuntime.h).
#include "debugger/RemoteRuntime.h"
#include "support/CompilerMutation.h"

#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/scheduler.h"

#include <algorithm>
#include <unordered_set>

#pragma GCC diagnostic ignored "-Winvalid-offsetof"

namespace saqut::debugger {

namespace {

constexpr size_t kThreadLimit = 1u << 20;
constexpr size_t kPageLimit = 1u << 22;

// A std::vector of pointers in the debuggee.
std::vector<uint64_t> pointerVector(const TracedProcess &process, uint64_t address) {
    uint64_t bounds[2] = {};
    std::vector<uint64_t> result;
    if (!process.read(address, bounds) || bounds[1] < bounds[0] ||
        (bounds[1] - bounds[0]) / 8 > kThreadLimit)
        return result;
    result.resize((bounds[1] - bounds[0]) / 8);
    if (!process.read(bounds[0], result.data(), result.size() * 8))
        result.clear();
    return result;
}

} // namespace

std::optional<RemoteThread> RemoteRuntime::record(uint64_t address) const {
    alignas(rt::GreenThread) unsigned char bytes[sizeof(rt::GreenThread)];
    if (!process_.read(address, bytes, sizeof bytes))
        return std::nullopt;
    auto word = [&](size_t offset) {
        uint64_t value = 0;
        __builtin_memcpy(&value, bytes + offset, sizeof value);
        return value;
    };
    if (word(offsetof(rt::GreenThread, magic)) != rt::kThreadMagic)
        return std::nullopt;
    RemoteThread thread;
    thread.record = address;
    thread.id = word(offsetof(rt::GreenThread, id));
    thread.state = bytes[offsetof(rt::GreenThread, state)];
    thread.entry = word(offsetof(rt::GreenThread, entryWithArgument));
    thread.savedStackPointer = word(offsetof(rt::GreenThread, savedStackPointer));
    thread.stackLow = word(offsetof(rt::GreenThread, stackLow));
    thread.stackTop = word(offsetof(rt::GreenThread, stackTop));
    thread.guardLow = word(offsetof(rt::GreenThread, guardLow));
    thread.guardHigh = word(offsetof(rt::GreenThread, guardHigh));
    return thread;
}

std::optional<RemoteThread> RemoteRuntime::threadOfStack(uint64_t stackPointer) const {
    return record(stackPointer & ~uint64_t(rt::config::kStackAlignBytes - 1));
}

// `Scheduler::live` is a libstdc++ unordered_map: a singly linked list of {next, key, value}
// whose head is the third word of the map.
std::vector<RemoteThread> RemoteRuntime::threads() const {
    std::vector<RemoteThread> result;
    uint64_t scheduler = 0, next = 0;
    if (!process_.read(isolate_ + offsetof(rt::Isolate, scheduler), scheduler) ||
        !process_.read(scheduler + offsetof(rt::Scheduler, live) + 16, next))
        return result;
    std::unordered_set<uint64_t> seen; // a broken list may loop
    int extra = 0;
    // mutation 298: a looped thread list is followed
    while (next != 0 && seen.size() < kThreadLimit &&
           (seen.insert(next).second || compilerMutation() == 298)) {
        if (compilerMutation() == 298 && ++extra > 100)
            break;
        uint64_t node[3] = {};
        if (!process_.read(next, node))
            break;
        if (auto found = record(node[2]); found && found->id == node[1])
            result.push_back(*found);
        next = node[0];
    }
    std::sort(result.begin(), result.end(),
              [](const RemoteThread &a, const RemoteThread &b) { return a.id < b.id; });
    return result;
}

std::optional<RemoteThread> RemoteRuntime::thread(uint64_t id) const {
    for (const RemoteThread &candidate : threads())
        if (candidate.id == id)
            return candidate;
    return std::nullopt;
}

std::optional<Registers> RemoteRuntime::savedRegisters(const RemoteThread &thread) const {
    uint64_t words[kSavedContextWords] = {};
    if (!process_.read(thread.savedStackPointer, words))
        return std::nullopt;
    return registersOfSavedContext(thread.savedStackPointer, words);
}

void RemoteRuntime::memoryUse(uint64_t &objects, uint64_t &bytes) const {
    int64_t live = 0;
    process_.read(isolate_ + offsetof(rt::Isolate, retiredLive), live);
    uint64_t total = 0;
    for (uint64_t memory : pointerVector(process_, isolate_ + offsetof(rt::Isolate, memories))) {
        int64_t count = 0;
        uint64_t heap = 0;
        if (process_.read(memory + offsetof(rt::Memory, live), count))
            live += count;
        if (!process_.read(memory + offsetof(rt::Memory, heap), heap))
            continue;
        for (size_t list : {offsetof(rt::Heap, pages), offsetof(rt::Heap, largePages)}) {
            uint64_t next = 0;
            process_.read(heap + list, next);
            std::unordered_set<uint64_t> seen; // a broken list may loop
            while (next != 0 && seen.size() < kPageLimit && seen.insert(next).second) {
                alignas(rt::Page) unsigned char page[sizeof(rt::Page)];
                if (!process_.read(next, page, sizeof page))
                    break;
                auto *view = reinterpret_cast<const rt::Page *>(page);
                total += view->classIndex == rt::kLargeClass
                             ? view->requested
                             : uint64_t(view->live) * view->blockBytes;
                __builtin_memcpy(&next, page + offsetof(rt::Page, next), sizeof next);
            }
        }
    }
    objects = live < 0 ? 0 : static_cast<uint64_t>(live);
    bytes = total;
}

} // namespace saqut::debugger
