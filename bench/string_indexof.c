// P7 bench, C twin of string_indexof.sqt. Build: cc -O2 bench/string_indexof.c -o string_indexof_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    size_t length = 10;
    char *text = malloc((length << 20) + 8);
    memset(text, 'a', length);
    for (int i = 0; i < 20; i++) {
        memcpy(text + length, text, length);
        length *= 2;
    }
    memcpy(text + length, "needle!", 7);
    length += 7;
    const char needle[] = "needle!";
    size_t width = 7;
    int64_t total = 0;
    for (int pass = 0; pass < 20; pass++) {
        long found = -1;
        for (size_t at = 0; at + width <= length; at++) {
            size_t k = 0;
            while (k < width && text[at + k] == needle[k]) k++;
            if (k == width) { found = (long)at; break; }
        }
        long letters = 0;
        for (long at = 0; at < found; at++)
            if (((unsigned char)text[at] & 0xC0) != 0x80) letters++;
        __asm__ volatile("" : : "r"(letters) : "memory");
        total += letters;
    }
    printf("%lld\n", (long long)total);
    free(text);
    return 0;
}
