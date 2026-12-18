// K-74 bench, C twin of string_to_bytes.sqt: a 10485760 byte text, copied 100 times (malloc, memcpy,
// read two bytes, free), the sum printed. The asm barrier keeps the compiler from forwarding the
// two reads to `text` and dropping the copy. Build: cc -O2 bench/string_to_bytes.c -o string_to_bytes_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char unit[] = "a\xC3\xA7\xE2\x82\xAC\xF0\x9F\x91\x8D"; // "aç€👍": 10 bytes
    size_t length = 10;
    char *text = malloc(10485760 + 1);
    memcpy(text, unit, length);
    for (int i = 0; i < 20; i++) {
        memcpy(text + length, text, length);
        length *= 2;
    }
    int64_t total = 0;
    for (int pass = 0; pass < 100; pass++) {
        unsigned char *copy = malloc(length);
        memcpy(copy, text, length);
        __asm__ volatile("" : : "r"(copy) : "memory"); // the copy must really be made
        total += copy[pass] + copy[length - 1 - pass];
        free(copy);
    }
    printf("%d\n", (int)total);
    free(text);
    return 0;
}
