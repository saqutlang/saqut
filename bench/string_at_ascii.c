// P8 bench, C twin of string_at_ascii.sqt. Build: cc -O2 bench/string_at_ascii.c -o string_at_ascii_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    size_t length = 10;
    char *text = malloc(length << 10);
    memcpy(text, "abcdefghij", 10);
    for (int i = 0; i < 10; i++) {
        memcpy(text + length, text, length);
        length *= 2;
    }
    int64_t total = 0;
    for (int pass = 0; pass < 5; pass++) {
        for (size_t i = 0; i < length; i++) {
            char *letter = malloc(2); // `at` gives a new one letter string
            letter[0] = text[i];
            letter[1] = 0;
            __asm__ volatile("" : : "r"(letter) : "memory");
            if (letter[0] == 'a') total++;
            free(letter);
        }
    }
    printf("%lld\n", (long long)total);
    free(text);
    return 0;
}
