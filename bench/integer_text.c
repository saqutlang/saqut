// K-74 bench, C twin of integer_text.sqt: 1M times snprintf("%d") and strtol, the values summed.
// Build: cc -O2 bench/integer_text.c -o integer_text_c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    int64_t total = 0;
    char text[16];
    for (int i = 0; i < 1000000; i++) {
        snprintf(text, sizeof text, "%d", i);
        total += strtol(text, NULL, 10);
    }
    printf("%d\n", (int)total);
    return 0;
}
