// A call tree with a bounded number of entries: one for each function on each path from the root.
// A function that is already on the path is entered again there, so recursion adds no depth. The
// report may read a tree while its thread still runs: entries never move, links are atomic.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>

namespace saqut::rt::lab {

inline constexpr uint32_t kRootNumber = 0xFFFFFFFF;
inline constexpr uint32_t kOtherNumber = 0xFFFFFFFE;   // what did not fit
inline constexpr uint32_t kThreadNumbers = 0x80000000; // + the index of a thread's origin

struct Node {
    Node(uint32_t number, Node *parent) : number(number), parent(parent) {}
    uint32_t number;
    Node *parent;
    std::atomic<Node *> first{nullptr}, next{nullptr};
    // Written by the thread the tree belongs to; the live pictures read them meanwhile.
    std::atomic<uint64_t> calls{0};
    std::atomic<uint64_t> self{0};   // ticks running in this function itself
    std::atomic<uint64_t> waited{0}; // ticks this function's thread was not running
};

// Of a counter with one writer: no locked instruction.
inline void bump(std::atomic<uint64_t> &counter, uint64_t by) {
    counter.store(counter.load(std::memory_order_relaxed) + by, std::memory_order_release);
}

class Tree {
  public:
    explicit Tree(size_t limit);
    // Safe from any thread, like the links.
    Node *root() { return root_; }
    // The entry for `number` called from `from`.
    Node *enter(Node *from, uint32_t number);
    // The child of `parent` for `number`; the entry for the rest once the tree is full.
    Node *child(Node *parent, uint32_t number);
    uint64_t folded() const { return folded_; }
    bool full() const { return nodes_.size() >= limit_; }

  private:
    Node *append(Node *parent, uint32_t number);
    std::deque<Node> nodes_;
    Node *root_ = nullptr;
    size_t limit_;
    uint64_t folded_ = 0;
    Node *other_ = nullptr;
};

} // namespace saqut::rt::lab
