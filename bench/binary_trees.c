// C twin of bench/binary_trees.sqt and binary_trees_small.sqt: malloc per node, recursive free.
// usage: binary_trees <depth> <passes>   (large: 20 19, small: 11 9768)
#include <stdio.h>
#include <stdlib.h>
// -DPAD16: 16 bytes of padding, the saQut node size (16-byte header + 2 pointers = 32 B, a 48 B malloc chunk); T-0b ablation
#ifdef PAD16
typedef struct Tree { struct Tree *left, *right; char pad[16]; } Tree;
#else
typedef struct Tree { struct Tree *left, *right; } Tree;
#endif
static Tree *build(int depth) {
    Tree *t = malloc(sizeof(Tree));
    if (depth == 0) { t->left = t->right = NULL; return t; }
    t->left = build(depth - 1);
    t->right = build(depth - 1);
    return t;
}
static int check(Tree *t) { return t->left ? 1 + check(t->left) + check(t->right) : 1; }
#ifdef SAQUT_DROP_ORDER
// -DSAQUT_DROP_ORDER: free in the order the saQut runtime does (an explicit LIFO list: pop a node,
// push its left then right child, free the node; right subtree first). T-0b ablation of the free order.
static void drop(Tree *root) {
    Tree *stack[128];
    int top = 0;
    stack[top++] = root;
    while (top) {
        Tree *o = stack[--top];
        if (o->left) { stack[top++] = o->left; stack[top++] = o->right; }
        free(o);
    }
}
#else
static void drop(Tree *t) {
    if (t->left) { drop(t->left); drop(t->right); }
    free(t);
}
#endif
int main(int argc, char **argv) {
    int depth = argc > 1 ? atoi(argv[1]) : 20, passes = argc > 2 ? atoi(argv[2]) : 19;
    long total = 0;
    for (int pass = 0; pass < passes; ++pass) {
        Tree *t = build(depth);
        total += check(t);
        drop(t);
    }
    printf("%ld\n", total);
    return 0;
}
