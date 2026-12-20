// C twin of bench/graph_cycles.sqt: a ring of 64 doubly linked nodes, walked and freed by hand.
// usage: graph_cycles [passes]   (default 150000)
#include <stdio.h>
#include <stdlib.h>
typedef struct Node { struct Node *next, *prev; int value; } Node;
static long pass(int seed) {
    Node *first = malloc(sizeof(Node)), *last = first;
    first->value = seed;
    for (int i = 1; i < 64; ++i) {
        Node *n = malloc(sizeof(Node));
        n->value = seed + i;
        last->next = n;
        n->prev = last;
        last = n;
    }
    last->next = first;
    first->prev = last;
    long total = 0;
    Node *cur = first;
    for (int step = 0; step < 64; ++step) { total += cur->value; cur = cur->next; }
    cur = first;
    for (int i = 0; i < 64; ++i) { Node *next = cur->next; free(cur); cur = next; }
    return total;
}
int main(int argc, char **argv) {
    int passes = argc > 1 ? atoi(argv[1]) : 150000;
    long total = 0;
    for (int i = 0; i < passes; ++i) total += pass(i % 5);
    printf("%ld\n", total);
    return 0;
}
