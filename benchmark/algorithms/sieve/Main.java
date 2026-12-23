// Sieve of Eratosthenes: strided writes to an array larger than the cache.
public class Main {
    static int sieve(int limit) {
        boolean[] prime = new boolean[limit + 1];
        java.util.Arrays.fill(prime, true);
        for (int i = 2; i * i <= limit; i++) {
            if (prime[i]) {
                for (int j = i * i; j <= limit; j += i) {
                    prime[j] = false;
                }
            }
        }
        int count = 0;
        int last = 0;
        for (int i = 2; i <= limit; i++) {
            if (prime[i]) {
                count = count + 1;
                last = i;
            }
        }
        return count * 31 + last;
    }

    public static void main(String[] args) {
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            long start = System.nanoTime();
            acc = sieve(10000000 + r);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
