// Sieve of Eratosthenes: strided writes to an array larger than the cache.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

static int32_t sieve(int32_t limit) {
    // one byte per value, as in the other languages (vector<bool> packs bits)
    std::vector<uint8_t> prime(limit + 1, true);
    for (int32_t i = 2; i * i <= limit; i++) {
        if (prime[i]) {
            for (int32_t j = i * i; j <= limit; j += i) {
                prime[j] = false;
            }
        }
    }
    int32_t count = 0;
    int32_t last = 0;
    for (int32_t i = 2; i <= limit; i++) {
        if (prime[i]) {
            count = count + 1;
            last = i;
        }
    }
    return count * 31 + last;
}

int main() {
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        auto start = std::chrono::steady_clock::now();
        acc = sieve(10000000 + r);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
