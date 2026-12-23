// Matrix multiplication: sequential array access, a loop that suits SIMD.
public class Main {
    static double[] matrix(int n, int step) {
        double[] m = new double[n * n];
        for (int i = 0; i < n * n; i++) {
            m[i] = (i * step % 10) * 0.5;
        }
        return m;
    }

    static int multiply(double[] a, double[] b, int n) {
        double[] c = new double[n * n];
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < n; k++) {
                double factor = a[i * n + k];
                for (int j = 0; j < n; j++) {
                    c[i * n + j] = c[i * n + j] + factor * b[k * n + j];
                }
            }
        }
        double sum = 0.0;
        for (int i = 0; i < n * n; i++) {
            sum = sum + c[i];
        }
        return (int) sum;
    }

    public static void main(String[] args) {
        int n = 400;
        double[] a = matrix(n, 7);
        double[] b = matrix(n, 3);
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            a[r] = r;
            long start = System.nanoTime();
            acc = multiply(a, b, n);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
