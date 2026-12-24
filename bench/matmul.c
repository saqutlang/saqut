// C twin of matmul.sqt: 400 x 400 double matrix multiplication, ROUNDS times.
// Build: cc -O3 bench/matmul.c -o matmul_c
#include <stdio.h>
#include <stdlib.h>
static double *matrix(int n, int step) {
    double *m = malloc(sizeof(double) * (size_t)(n * n));
    for (int i = 0; i < n * n; i++) m[i] = (i * step % 10) * 0.5;
    return m;
}
__attribute__((noinline)) static int multiply(const double *a, const double *b, int n) {
    double *c = calloc((size_t)(n * n), sizeof(double));
    for (int i = 0; i < n; i++)
        for (int k = 0; k < n; k++) {
            double factor = a[i * n + k];
            for (int j = 0; j < n; j++) c[i * n + j] = c[i * n + j] + factor * b[k * n + j];
        }
    double sum = 0.0;
    for (int i = 0; i < n * n; i++) sum = sum + c[i];
    free(c);
    return (int)sum;
}
int main(void) {
    int n = 400;
    double *a = matrix(n, 7);
    double *b = matrix(n, 3);
    int total = 0;
    for (int r = 0; r < 7; r++) {
        a[r] = r;
        total += multiply(a, b, n) % 1000;
    }
    printf("%d\n", total);
    free(a);
    free(b);
    return 0;
}
