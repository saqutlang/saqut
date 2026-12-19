// P8 bench, C twin of string_at_turkish.sqt. Build: cc -O2 bench/string_at_turkish.c -o string_at_turkish_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char unit[] = "ışığı"; // 5 letters, 10 bytes
    size_t length = sizeof unit - 1;
    char *text = malloc(length << 11);
    memcpy(text, unit, length);
    for (int i = 0; i < 11; i++) {
        memcpy(text + length, text, length);
        length *= 2;
    }
    size_t letters = 0;
    for (size_t i = 0; i < length; i++)
        if (((unsigned char)text[i] & 0xC0) != 0x80) letters++;
    int64_t total = 0;
    for (int pass = 0; pass < 5; pass++) {
        for (size_t index = 0; index < letters; index++) {
            size_t offset = 0, seen = 0; // the byte offset of letter `index`: a walk from the start
            while (seen < index) {
                offset++;
                while (offset < length && ((unsigned char)text[offset] & 0xC0) == 0x80) offset++;
                seen++;
            }
            size_t stop = offset + 1;
            while (stop < length && ((unsigned char)text[stop] & 0xC0) == 0x80) stop++;
            char *letter = malloc(stop - offset + 1);
            memcpy(letter, text + offset, stop - offset);
            letter[stop - offset] = 0;
            __asm__ volatile("" : : "r"(letter) : "memory");
            if (stop - offset == 2 && (unsigned char)letter[0] == 0xC4 && (unsigned char)letter[1] == 0xB1) total++;
            free(letter);
        }
    }
    printf("%lld\n", (long long)total);
    free(text);
    return 0;
}
