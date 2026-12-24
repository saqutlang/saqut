// C twin of array_sum.sqt. Build: cc -O3 bench/array_sum.c -o array_sum_c
#include <stdio.h>
#include <stdlib.h>
__attribute__((noinline)) static long long pass_over(const int *values, int *scaled, int n, int pass) {
    long long total = 0;
    for (int i = 0; i < n; i++) scaled[i] = values[i] * 3 + pass;
    for (int i = 0; i < n; i++) total += scaled[i];
    return total;
}
int main(void) {
    int n = 10000;
    int *values = malloc(sizeof(int) * (size_t)n), *scaled = malloc(sizeof(int) * (size_t)n);
    for (int i = 0; i < n; i++) values[i] = i % 1000;
    long long total = 0;
    for (int pass = 0; pass < 30000; pass++) total += pass_over(values, scaled, n, pass);
    printf("%lld\n", total);
    free(values);
    free(scaled);
    return 0;
}
