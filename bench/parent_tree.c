// C twin of bench/parent_tree.sqt: malloc per node, parent pointers, recursive free.
#include <stdio.h>
#include <stdlib.h>
typedef struct Node { struct Node *parent, *left, *right; } Node;
static Node *build(int depth, Node *parent) {
    Node *n = malloc(sizeof(Node));
    n->parent = parent; n->left = n->right = NULL;
    if (depth > 0) { n->left = build(depth - 1, n); n->right = build(depth - 1, n); }
    return n;
}
static int rootDistance(Node *n) { int s = 0; for (Node *c = n->parent; c; c = c->parent) ++s; return s; }
static int walk(Node *n) {
    int t = rootDistance(n);
    return n->left ? t + walk(n->left) + walk(n->right) : t;
}
static void drop(Node *n) { if (n->left) { drop(n->left); drop(n->right); } free(n); }
int main(void) {
    long total = 0;
    for (int pass = 0; pass < 40; ++pass) { Node *r = build(16, NULL); total += walk(r); drop(r); }
    printf("%ld\n", total);
    return 0;
}
