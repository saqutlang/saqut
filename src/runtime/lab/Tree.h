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
    uint64_t calls = 0;
    uint64_t self = 0;   // ticks running in this function itself
    uint64_t waited = 0; // ticks this function's thread was not running
};

class Tree {
  public:
    explicit Tree(size_t limit);
    Node *root() { return &nodes_.front(); }
    // The entry for `number` called from `from`.
    Node *enter(Node *from, uint32_t number);
    // The child of `parent` for `number`; the entry for the rest once the tree is full.
    Node *child(Node *parent, uint32_t number);
    uint64_t folded() const { return folded_; }
    bool full() const { return nodes_.size() >= limit_; }

  private:
    Node *append(Node *parent, uint32_t number);
    std::deque<Node> nodes_;
    size_t limit_;
    uint64_t folded_ = 0;
    Node *other_ = nullptr;
};

} // namespace saqut::rt::lab
