// C twin of bench/tree_parse.sqt: the same fixed-seed generator and recursive-descent parser. One
// malloc per node, string values are malloc'd copies, children live in a realloc'd array (4, 8, 16, ...).
// usage: tree_parse [passes]   (30)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct Node { int kind; long num; char *text; struct Node **kids; int count, cap; } Node;
static long rngState = 12345;
static int next(int limit) {
    rngState = (rngState * 1103515245 + 12345) % 2147483648;
    return (int)((rngState / 65536) % limit);
}
static unsigned char *out; static size_t outLen, outCap;
static void putByte(int v) {
    if (outLen == outCap) { outCap = outCap ? outCap * 2 : 4; out = realloc(out, outCap); }
    out[outLen++] = (unsigned char)v;
}
static void putNumber(void) {
    int digits = 1 + next(6);
    putByte(49 + next(9));
    for (int i = 1; i < digits; ++i) putByte(48 + next(10));
}
static void putString(void) {
    int length = 4 + next(7);
    putByte(34);
    for (int i = 0; i < length; ++i) putByte(97 + next(26));
    putByte(34);
}
static void generate(int depth) {
    int pick = next(100);
    if (depth < 8 && pick < 40) {
        putByte(91);
        int count = 3 + next(7);
        for (int i = 0; i < count; ++i) { if (i > 0) putByte(44); generate(depth + 1); }
        putByte(93);
    } else if (depth < 8 && pick < 60) {
        putByte(123);
        int count = 3 + next(7);
        for (int i = 0; i < count; ++i) { if (i > 0) putByte(44); putString(); putByte(58); generate(depth + 1); }
        putByte(125);
    } else if (pick < 80) putNumber();
    else putString();
}
static Node *newNode(int kind) {
    Node *n = malloc(sizeof(Node));
    n->kind = kind; n->num = 0; n->text = NULL; n->kids = NULL; n->count = n->cap = 0;
    return n;
}
static void push(Node *n, Node *kid) {
    if (n->count == n->cap) { n->cap = n->cap ? n->cap * 2 : 4; n->kids = realloc(n->kids, (size_t)n->cap * sizeof(Node *)); }
    n->kids[n->count++] = kid;
}
static const unsigned char *data; static size_t pos;
static char *parseText(void) {
    ++pos;
    size_t start = pos;
    while (data[pos] != 34) ++pos;
    char *t = malloc(pos - start + 1);
    memcpy(t, data + start, pos - start); t[pos - start] = 0;
    ++pos;
    return t;
}
static Node *parseValue(void) {
    int c = data[pos];
    if (c == 91) {
        Node *n = newNode(2); ++pos;
        for (;;) { push(n, parseValue()); int nx = data[pos++]; if (nx == 93) break; }
        return n;
    }
    if (c == 123) {
        Node *n = newNode(3); ++pos;
        for (;;) {
            Node *m = newNode(4);
            m->text = parseText(); ++pos;
            push(m, parseValue());
            push(n, m);
            int nx = data[pos++]; if (nx == 125) break;
        }
        return n;
    }
    if (c == 34) { Node *n = newNode(1); n->text = parseText(); return n; }
    Node *n = newNode(0);
    long v = 0;
    while (data[pos] >= 48 && data[pos] <= 57) { v = v * 10 + (data[pos] - 48); ++pos; }
    n->num = v;
    return n;
}
static long checksum(Node *n) {
    long len = n->text ? (long)strlen(n->text) : 0;
    long sum = ((long)n->kind * 7 + n->num + len + n->count) % 1000000007;
    for (int i = 0; i < n->count; ++i) sum = (sum * 31 + checksum(n->kids[i])) % 1000000007;
    return sum;
}
static void drop(Node *n) {
    for (int i = 0; i < n->count; ++i) drop(n->kids[i]);
    free(n->kids); free(n->text); free(n);
}
int main(int argc, char **argv) {
    int passes = argc > 1 ? atoi(argv[1]) : 30;
    putByte(91);
    int first = 1;
    while (outLen < 2000000) { if (!first) putByte(44); first = 0; generate(1); }
    putByte(93);
    printf("%zu\n", outLen);
    data = out;
    long total = 0;
    for (int pass = 0; pass < passes; ++pass) {
        pos = 0;
        Node *root = parseValue();
        total = (total + checksum(root)) % 1000000007;
        drop(root);
    }
    printf("%ld\n", total);
    return 0;
}
