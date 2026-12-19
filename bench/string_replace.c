// P7 bench, C twin of string_replace.sqt. Build: cc -O2 bench/string_replace.c -o string_replace_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char unit[] = "abcabcabcabcabcabcabcabc";
    size_t length = sizeof unit - 1;
    char *text = malloc(length << 18);
    memcpy(text, unit, length);
    for (int i = 0; i < 18; i++) {
        memcpy(text + length, text, length);
        length *= 2;
    }
    int64_t total = 0;
    for (int pass = 0; pass < 5; pass++) {
        size_t matches = 0;
        for (size_t at = 0; at + 1 < length;) {
            if (text[at] == 'b' && text[at + 1] == 'c') { matches++; at += 2; } else at++;
        }
        char *result = malloc(length + matches + 1);
        size_t out = 0;
        for (size_t at = 0; at < length;) {
            if (at + 1 < length && text[at] == 'b' && text[at + 1] == 'c') {
                memcpy(result + out, "xyz", 3);
                out += 3;
                at += 2;
            } else result[out++] = text[at++];
        }
        __asm__ volatile("" : : "r"(result) : "memory");
        total += (int64_t)out;
        free(result);
    }
    printf("%lld\n", (long long)total);
    free(text);
    return 0;
}
