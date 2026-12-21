// C twin of bench/global_counter.sqt: a module-level variable updated in a hot loop.
#include <stdio.h>
static long counter = 0;
static long step = 3;
static void bump(void) { counter = counter + step; }
int main(void) {
    for (int i = 0; i < 300000000; i = i + 1) bump();
    printf("%ld\n", counter);
    return 0;
}
