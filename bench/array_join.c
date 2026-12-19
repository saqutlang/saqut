// P7 bench, C twin of array_join.sqt. Build: cc -O2 bench/array_join.c -o array_join_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    char **words = malloc(200000 * sizeof *words);
    for (int i = 0; i < 200000; i++) words[i] = strdup("abcde");
    int64_t total = 0;
    for (int pass = 0; pass < 20; pass++) {
        size_t length = 0;
        for (int i = 0; i < 200000; i++) length += strlen(words[i]) + (i ? 1 : 0);
        char *joined = malloc(length + 1);
        size_t out = 0;
        for (int i = 0; i < 200000; i++) {
            if (i) joined[out++] = ',';
            size_t size = strlen(words[i]);
            memcpy(joined + out, words[i], size);
            out += size;
        }
        joined[out] = 0;
        __asm__ volatile("" : : "r"(joined) : "memory");
        total += (int64_t)out;
        free(joined);
    }
    printf("%lld\n", (long long)total);
    return 0;
}
