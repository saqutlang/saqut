// N queens with bit masks: recursion over a few local values.
public class Main {
    static int solve(int all, int columns, int left, int right) {
        if (columns == all) {
            return 1;
        }
        int count = 0;
        int free = all & ~(columns | left | right);
        while (free != 0) {
            int bit = free & -free;
            free = free - bit;
            count = count + solve(all, columns | bit, (left | bit) << 1, (right | bit) >> 1);
        }
        return count;
    }

    public static void main(String[] args) {
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            long start = System.nanoTime();
            acc = solve((1 << (13 + acc / 2000000000)) - 1, 0, 0, 0);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
