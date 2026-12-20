// C twin of bench/binary_trees.sqt and binary_trees_small.sqt: malloc per node, recursive free.
// usage: binary_trees <depth> <passes>   (large: 20 19, small: 11 9768)
#include <stdio.h>
#include <stdlib.h>
typedef struct Tree { struct Tree *left, *right; } Tree;
static Tree *build(int depth) {
    Tree *t = malloc(sizeof(Tree));
    if (depth == 0) { t->left = t->right = NULL; return t; }
    t->left = build(depth - 1);
    t->right = build(depth - 1);
    return t;
}
static int check(Tree *t) { return t->left ? 1 + check(t->left) + check(t->right) : 1; }
static void drop(Tree *t) {
    if (t->left) { drop(t->left); drop(t->right); }
    free(t);
}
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
