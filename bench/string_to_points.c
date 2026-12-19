// P6 bench, C twin of string_to_points.sqt: a 10485760 byte text decoded to code points 20 times
// (a counting pass, then malloc and a decoding pass), the sum printed. Build:
// cc -O2 bench/string_to_points.c -o string_to_points_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char unit[] = "a\xC3\xA7\xE2\x82\xAC\xF0\x9F\x91\x8D"; // "aç€👍": 10 bytes
    size_t length = 10;
    unsigned char *text = malloc(10485760 + 4);
    memcpy(text, unit, length);
    for (int i = 0; i < 20; i++) {
        memcpy(text + length, text, length);
        length *= 2;
    }
    memset(text + length, 0, 4);
    int64_t total = 0;
    for (int pass = 0; pass < 20; pass++) {
        size_t count = 0;
        for (size_t at = 0; at < length;) {
            unsigned char lead = text[at];
            at += lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            count++;
        }
        uint32_t *points = malloc(count * sizeof(uint32_t));
        size_t slot = 0;
        for (size_t at = 0; at < length;) {
            unsigned char lead = text[at];
            uint32_t point;
            size_t width;
            if (lead < 0x80) { point = lead; width = 1; }
            else if (lead < 0xE0) { point = ((lead & 0x1F) << 6) | (text[at + 1] & 0x3F); width = 2; }
            else if (lead < 0xF0) { point = ((lead & 0x0F) << 12) | ((text[at + 1] & 0x3F) << 6) | (text[at + 2] & 0x3F); width = 3; }
            else { point = ((lead & 0x07) << 18) | ((text[at + 1] & 0x3F) << 12) | ((text[at + 2] & 0x3F) << 6) | (text[at + 3] & 0x3F); width = 4; }
            points[slot++] = point;
            at += width;
        }
        __asm__ volatile("" : : "r"(points) : "memory");
        total += points[pass] + points[count - 1 - pass];
        free(points);
    }
    printf("%d\n", (int)total);
    free(text);
    return 0;
}
