// The bounded call tree (runtime/lab/Tree.h).
#include "runtime/lab/Tree.h"

#include "runtime/heap.h"

namespace saqut::rt::lab {

Tree::Tree(size_t limit) : limit_(limit) { nodes_.emplace_back(kRootNumber, nullptr); }

Node *Tree::append(Node *parent, uint32_t number) {
    stackHeadroom(); // a stack overflow must not come while the allocator is locked
    Node &node = nodes_.emplace_back(number, parent);
    node.next.store(parent->first.load(std::memory_order_relaxed), std::memory_order_relaxed);
    parent->first.store(&node, std::memory_order_release);
    return &node;
}

Node *Tree::child(Node *parent, uint32_t number) {
    for (Node *node = parent->first.load(std::memory_order_acquire); node;
         node = node->next.load(std::memory_order_acquire))
        if (node->number == number)
            return node;
    if (!full() || number >= kThreadNumbers) // the threads are always told apart
        return append(parent, number);
    ++folded_;
    if (!other_)
        other_ = append(root(), kOtherNumber);
    return other_;
}

Node *Tree::enter(Node *from, uint32_t number) {
    for (Node *node = from; node; node = node->parent)
        if (node->number == number)
            return node;
    return child(from, number);
}

} // namespace saqut::rt::lab
