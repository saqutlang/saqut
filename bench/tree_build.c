// C twin of bench/tree_build.sqt: a complete 31-node tree (leaf value sums) built with malloc and freed.
// usage: tree_build [passes]   (default 2000000)
#include <stdio.h>
#include <stdlib.h>
typedef struct Node { struct Node *a, *b; int value; } Node;
static Node *make(int level, int v) {
    Node *n = malloc(sizeof(Node));
    n->value = v;
    if (level == 0) { n->a = n->b = NULL; return n; }
    n->a = make(level - 1, v);
    n->b = make(level - 1, v + (1 << (level - 1)));
    return n;
}
static int sum(Node *n) { return n->a ? sum(n->a) + sum(n->b) : n->value; }
static void drop(Node *n) { if (n->a) { drop(n->a); drop(n->b); } free(n); }
int main(int argc, char **argv) {
    int passes = argc > 1 ? atoi(argv[1]) : 2000000;
    long total = 0;
    for (int pass = 0; pass < passes; ++pass) {
        Node *t = make(4, pass % 7);
        total += sum(t);
        drop(t);
    }
    printf("%ld\n", total);
    return 0;
}
