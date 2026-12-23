// The longest Collatz chain: 64 bit integer arithmetic and branches.
public class Main {
    static int collatz(int first, int count) {
        int best = 0;
        int bestLength = 0;
        for (int i = 0; i < count; i++) {
            long n = first + i;
            int length = 1;
            while (n != 1) {
                if (n % 2 == 0) {
                    n = n / 2;
                } else {
                    n = 3 * n + 1;
                }
                length = length + 1;
            }
            if (length > bestLength) {
                bestLength = length;
                best = first + i;
            }
        }
        return best * 31 + bestLength;
    }

    public static void main(String[] args) {
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            long start = System.nanoTime();
            acc = collatz(r * 300000 + 1, 300000);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
