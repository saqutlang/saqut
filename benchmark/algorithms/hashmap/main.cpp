// Hand written open addressing hash table: random memory access.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

static std::vector<int32_t> randomValues(int64_t seed, int32_t count) {
    std::vector<int32_t> values(count);
    int64_t x = seed;
    for (int32_t i = 0; i < count; i++) {
        x = x * 48271 % 2147483647;
        values[i] = static_cast<int32_t>(x % 4000000) + 1;
    }
    return values;
}

static int32_t findSlot(const std::vector<int32_t>& table, int32_t key, int32_t mask) {
    int32_t slot = static_cast<int32_t>(static_cast<uint32_t>(key) * 2654435769u) & mask;
    while (table[slot] != 0 && table[slot] != key) {
        slot = (slot + 1) & mask;
    }
    return slot;
}

static int32_t countKeys(const std::vector<int32_t>& keys, int32_t count) {
    int32_t mask = 4194304 - 1;
    std::vector<int32_t> table(mask + 1);
    std::vector<int32_t> counts(mask + 1);
    int32_t distinct = 0;
    for (int32_t i = 0; i < count; i++) {
        int32_t slot = findSlot(table, keys[i], mask);
        if (table[slot] == 0) {
            table[slot] = keys[i];
            distinct = distinct + 1;
        }
        counts[slot] = counts[slot] + 1;
    }
    int32_t hits = 0;
    for (int32_t i = 0; i < count; i++) {
        int32_t slot = findSlot(table, keys[i] + (i & 1), mask);
        hits = hits + counts[slot];
    }
    return distinct * 31 + hits;
}

int main() {
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        std::vector<int32_t> keys = randomValues(r + 1, 2000000);
        auto start = std::chrono::steady_clock::now();
        acc = countKeys(keys, 2000000);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
