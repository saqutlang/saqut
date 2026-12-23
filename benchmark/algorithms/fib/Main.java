// Recursive Fibonacci: the cost of a function call.
public class Main {
    static int fib(int n) {
        if (n < 2) {
            return n;
        }
        return fib(n - 1) + fib(n - 2);
    }

    public static void main(String[] args) {
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            long start = System.nanoTime();
            acc = fib(35 + acc / 2000000000);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
