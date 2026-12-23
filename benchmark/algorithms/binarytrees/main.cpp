// Binary trees: allocating and releasing many small objects.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>

struct Node {
    std::unique_ptr<Node> left;
    std::unique_ptr<Node> right;
};

static std::unique_ptr<Node> build(int32_t depth) {
    auto node = std::make_unique<Node>();
    if (depth > 0) {
        node->left = build(depth - 1);
        node->right = build(depth - 1);
    }
    return node;
}

static int32_t count(const Node& node) {
    if (node.left && node.right) {
        return 1 + count(*node.left) + count(*node.right);
    }
    return 1;
}

static int32_t run(int32_t depth, int32_t trees) {
    int32_t total = 0;
    for (int32_t i = 0; i < trees; i++) {
        auto tree = build(depth);
        total = total + count(*tree);
    }
    return total;
}

int main() {
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        auto start = std::chrono::steady_clock::now();
        acc = run(16, 20 + acc / 2000000000);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
