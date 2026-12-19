// P7 bench, C twin of string_split.sqt. Build: cc -O2 bench/string_split.c -o string_split_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char unit[] = "alpha,beta,gamma,delta,";
    size_t length = sizeof unit - 1;
    char *text = malloc((size_t)length << 18);
    memcpy(text, unit, length);
    for (int i = 0; i < 18; i++) {
        memcpy(text + length, text, length);
        length *= 2;
    }
    int64_t total = 0;
    for (int pass = 0; pass < 5; pass++) {
        size_t capacity = 1024, count = 0;
        char **pieces = malloc(capacity * sizeof *pieces);
        size_t *sizes = malloc(capacity * sizeof *sizes);
        const char *start = text, *end = text + length;
        while (1) {
            const char *found = memchr(start, ',', (size_t)(end - start));
            size_t size = found ? (size_t)(found - start) : (size_t)(end - start);
            if (count == capacity) {
                capacity *= 2;
                pieces = realloc(pieces, capacity * sizeof *pieces);
                sizes = realloc(sizes, capacity * sizeof *sizes);
            }
            pieces[count] = malloc(size + 1);
            memcpy(pieces[count], start, size);
            sizes[count++] = size;
            if (!found) break;
            start = found + 1;
        }
        total += (int64_t)count + (int64_t)sizes[count - 2];
        for (size_t i = 0; i < count; i++) free(pieces[i]);
        free(pieces);
        free(sizes);
    }
    printf("%lld\n", (long long)total);
    free(text);
    return 0;
}
