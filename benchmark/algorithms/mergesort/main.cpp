// Hand written merge sort: array reads and writes, unpredictable branches.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

static std::vector<int32_t> randomValues(int64_t seed, int32_t count) {
    std::vector<int32_t> values(count);
    int64_t x = seed;
    for (int32_t i = 0; i < count; i++) {
        x = x * 48271 % 2147483647;
        values[i] = static_cast<int32_t>(x);
    }
    return values;
}

static void sortRange(std::vector<int32_t>& values, std::vector<int32_t>& temp, int32_t low, int32_t high) {
    if (high - low < 2) {
        return;
    }
    int32_t middle = low + (high - low) / 2;
    sortRange(values, temp, low, middle);
    sortRange(values, temp, middle, high);
    int32_t left = low;
    int32_t right = middle;
    for (int32_t k = low; k < high; k++) {
        if (left < middle && (right >= high || values[left] <= values[right])) {
            temp[k] = values[left];
            left = left + 1;
        } else {
            temp[k] = values[right];
            right = right + 1;
        }
    }
    for (int32_t k = low; k < high; k++) {
        values[k] = temp[k];
    }
}

static int32_t mergeSort(std::vector<int32_t>& values, int32_t count) {
    std::vector<int32_t> temp(count);
    sortRange(values, temp, 0, count);
    uint32_t hash = 0;  // unsigned: overflow wraps
    for (int32_t i = 0; i < count; i += 1000) {
        hash = hash * 31 + static_cast<uint32_t>(values[i]);
    }
    return static_cast<int32_t>(hash);
}

int main() {
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        std::vector<int32_t> values = randomValues(r + 1, 1000000);
        auto start = std::chrono::steady_clock::now();
        acc = mergeSort(values, 1000000);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
