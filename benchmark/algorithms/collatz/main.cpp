// The longest Collatz chain: 64 bit integer arithmetic and branches.
#include <chrono>
#include <cstdint>
#include <cstdio>

static int32_t collatz(int32_t first, int32_t count) {
    int32_t best = 0;
    int32_t bestLength = 0;
    for (int32_t i = 0; i < count; i++) {
        int64_t n = first + i;
        int32_t length = 1;
        while (n != 1) {
            if (n % 2 == 0) {
                n = n / 2;
            } else {
                n = 3 * n + 1;
            }
            length = length + 1;
        }
        if (length > bestLength) {
            bestLength = length;
            best = first + i;
        }
    }
    return best * 31 + bestLength;
}

int main() {
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        auto start = std::chrono::steady_clock::now();
        acc = collatz(r * 300000 + 1, 300000);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
