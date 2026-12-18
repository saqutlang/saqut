// K-74 bench, C twin of foreach_sum.sqt: 10M ints, summed into a 64-bit total, 100 passes.
// Build: cc -O2 bench/foreach_sum.c -o foreach_sum_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    const int count = 10000000;
    int *values = malloc(sizeof(int) * (size_t)count);
    for (int i = 0; i < count; i++) values[i] = i % 1000;
    int64_t total = 0;
    for (int pass = 0; pass < 100; pass++)
        for (int i = 0; i < count; i++) total += values[i];
    printf("%d\n", (int)total);
    free(values);
    return 0;
}
