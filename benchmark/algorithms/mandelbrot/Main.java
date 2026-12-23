// Mandelbrot set: double arithmetic without memory access.
public class Main {
    static int mandelbrot(int size, int limit, double shift) {
        int total = 0;
        for (int py = 0; py < size; py++) {
            double cy = py * 2.0 / size - 1.0;
            for (int px = 0; px < size; px++) {
                double cx = px * 3.0 / size - 2.0 + shift;
                double x = 0.0;
                double y = 0.0;
                int step = 0;
                while (step < limit && x * x + y * y <= 4.0) {
                    double next = x * x - y * y + cx;
                    y = 2.0 * x * y + cy;
                    x = next;
                    step = step + 1;
                }
                total = total + step;
            }
        }
        return total;
    }

    public static void main(String[] args) {
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            long start = System.nanoTime();
            acc = mandelbrot(512, 256, r * 0.0009765625);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
