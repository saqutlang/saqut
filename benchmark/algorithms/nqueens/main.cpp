// N queens with bit masks: recursion over a few local values.
#include <chrono>
#include <cstdint>
#include <cstdio>

static int32_t solve(int32_t all, int32_t columns, int32_t left, int32_t right) {
    if (columns == all) {
        return 1;
    }
    int32_t count = 0;
    int32_t free = all & ~(columns | left | right);
    while (free != 0) {
        int32_t bit = free & -free;
        free = free - bit;
        count = count + solve(all, columns | bit, (left | bit) << 1, (right | bit) >> 1);
    }
    return count;
}

int main() {
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        auto start = std::chrono::steady_clock::now();
        acc = solve((1 << (13 + acc / 2000000000)) - 1, 0, 0, 0);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
