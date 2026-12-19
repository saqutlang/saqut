// P7 bench, C twin of array_map.sqt. Build: cc -O2 bench/array_map.c -o array_map_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    int *values = malloc(5000000 * sizeof(int));
    for (int i = 0; i < 5000000; i++) values[i] = i % 1000;
    int64_t total = 0;
    for (int pass = 0; pass < 10; pass++) {
        int *mapped = malloc(5000000 * sizeof(int));
        for (int i = 0; i < 5000000; i++) mapped[i] = values[i] * 2 + 1;
        __asm__ volatile("" : : "r"(mapped) : "memory");
        total += mapped[4999999];
        free(mapped);
    }
    printf("%lld\n", (long long)total);
    free(values);
    return 0;
}
