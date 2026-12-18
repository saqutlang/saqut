// K-74 bench, C twin of foreach_codepoints.sqt: decode UTF-8 code points of a 10485760-byte string,
// count them, 50 passes. Build: cc -O2 bench/foreach_codepoints.c -o foreach_codepoints_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char unit[] = "a\xc3\xa7\xe2\x82\xac\xf0\x9f\x91\x8d";
    size_t length = sizeof(unit) - 1;
    size_t size = length << 20;
    unsigned char *text = malloc(size);
    for (size_t i = 0; i < (1u << 20); i++) memcpy(text + i * length, unit, length);
    int64_t count = 0;
    for (int pass = 0; pass < 50; pass++) {
        for (size_t i = 0; i < size;) {
            uint32_t lead = text[i], cp, width;
            if (lead < 0x80) { cp = lead; width = 1; }
            else if (lead < 0xE0) { cp = ((lead & 0x1F) << 6) | (text[i + 1] & 0x3F); width = 2; }
            else if (lead < 0xF0) {
                cp = ((lead & 0x0F) << 12) | ((text[i + 1] & 0x3F) << 6) | (text[i + 2] & 0x3F);
                width = 3;
            } else {
                cp = ((lead & 0x07) << 18) | ((text[i + 1] & 0x3F) << 12) |
                     ((text[i + 2] & 0x3F) << 6) | (text[i + 3] & 0x3F);
                width = 4;
            }
            (void)cp;
            count++;
            i += width;
        }
    }
    printf("%d\n", (int)count);
    free(text);
    return 0;
}
