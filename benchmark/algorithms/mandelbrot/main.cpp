// Mandelbrot set: double arithmetic without memory access.
#include <chrono>
#include <cstdint>
#include <cstdio>

static int32_t mandelbrot(int32_t size, int32_t limit, double shift) {
    int32_t total = 0;
    for (int32_t py = 0; py < size; py++) {
        double cy = py * 2.0 / size - 1.0;
        for (int32_t px = 0; px < size; px++) {
            double cx = px * 3.0 / size - 2.0 + shift;
            double x = 0.0;
            double y = 0.0;
            int32_t step = 0;
            while (step < limit && x * x + y * y <= 4.0) {
                double next = x * x - y * y + cx;
                y = 2.0 * x * y + cy;
                x = next;
                step = step + 1;
            }
            total = total + step;
        }
    }
    return total;
}

int main() {
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        auto start = std::chrono::steady_clock::now();
        acc = mandelbrot(512, 256, r * 0.0009765625);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
