// Matrix multiplication: sequential array access, a loop that suits SIMD.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

static std::vector<double> matrix(int32_t n, int32_t step) {
    std::vector<double> m(n * n);
    for (int32_t i = 0; i < n * n; i++) {
        m[i] = (i * step % 10) * 0.5;
    }
    return m;
}

static int32_t multiply(const std::vector<double>& a, const std::vector<double>& b, int32_t n) {
    std::vector<double> c(n * n);
    for (int32_t i = 0; i < n; i++) {
        for (int32_t k = 0; k < n; k++) {
            double factor = a[i * n + k];
            for (int32_t j = 0; j < n; j++) {
                c[i * n + j] = c[i * n + j] + factor * b[k * n + j];
            }
        }
    }
    double sum = 0.0;
    for (int32_t i = 0; i < n * n; i++) {
        sum = sum + c[i];
    }
    return static_cast<int32_t>(sum);
}

int main() {
    int32_t n = 400;
    std::vector<double> a = matrix(n, 7);
    std::vector<double> b = matrix(n, 3);
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        a[r] = r;
        auto start = std::chrono::steady_clock::now();
        acc = multiply(a, b, n);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
