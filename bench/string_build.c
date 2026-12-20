// C twin of bench/string_build.sqt: a malloc'd chunk grown by concatenation (a new block per append,
// like an immutable string), split into malloc'd pieces, everything freed.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *concat(char *a, const char *b, size_t bl) {
    size_t al = strlen(a);
    char *r = malloc(al + bl + 1);
    memcpy(r, a, al); memcpy(r + al, b, bl); r[al + bl] = 0;
    free(a);
    return r;
}
int main(void) {
    char *chunk = calloc(1, 1);
    long total = 0;
    for (int i = 0; i < 400000; ++i) {
        char piece[40];
        int n = snprintf(piece, sizeof piece, "item%d,", i);
        chunk = concat(chunk, piece, (size_t)n);
        if (i % 200 == 199) {
            size_t len = strlen(chunk);
            char *start = chunk;
            for (size_t k = 0; k <= len; ++k)
                if (k == len || chunk[k] == ',') {
                    char *p = malloc(k - (size_t)(start - chunk) + 1);
                    memcpy(p, start, k - (size_t)(start - chunk)); p[k - (size_t)(start - chunk)] = 0;
                    total += (long)(k - (size_t)(start - chunk));
                    free(p);
                    start = chunk + k + 1;
                }
            free(chunk); chunk = calloc(1, 1);
        }
    }
    free(chunk);
    printf("%ld\n", total);
    return 0;
}
