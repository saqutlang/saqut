// P7 bench, C twin of array_sort.sqt. Build: cc -O2 bench/array_sort.c -o array_sort_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int compare(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}
int main(void) {
    int64_t seed = 12345;
    int *source = malloc(1000000 * sizeof(int));
    for (int i = 0; i < 1000000; i++) {
        seed = (seed * 1103515245 + 12345) % 2147483648LL;
        source[i] = (int)seed;
    }
    int64_t total = 0;
    for (int pass = 0; pass < 3; pass++) {
        int *values = malloc(1000000 * sizeof(int));
        memcpy(values, source, 1000000 * sizeof(int));
        qsort(values, 1000000, sizeof(int), compare);
        for (int i = 0; i < 1000000; i += 100000) total += values[i];
        free(values);
    }
    printf("%lld\n", (long long)total);
    free(source);
    return 0;
}
