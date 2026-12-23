// Hand written open addressing hash table: random memory access.
public class Main {
    static int[] randomValues(long seed, int count) {
        int[] values = new int[count];
        long x = seed;
        for (int i = 0; i < count; i++) {
            x = x * 48271 % 2147483647;
            values[i] = (int) (x % 4000000) + 1;
        }
        return values;
    }

    static int findSlot(int[] table, int key, int mask) {
        int slot = (key * -1640531527) & mask;
        while (table[slot] != 0 && table[slot] != key) {
            slot = (slot + 1) & mask;
        }
        return slot;
    }

    static int countKeys(int[] keys, int count) {
        int mask = 4194304 - 1;
        int[] table = new int[mask + 1];
        int[] counts = new int[mask + 1];
        int distinct = 0;
        for (int i = 0; i < count; i++) {
            int slot = findSlot(table, keys[i], mask);
            if (table[slot] == 0) {
                table[slot] = keys[i];
                distinct = distinct + 1;
            }
            counts[slot] = counts[slot] + 1;
        }
        int hits = 0;
        for (int i = 0; i < count; i++) {
            int slot = findSlot(table, keys[i] + (i & 1), mask);
            hits = hits + counts[slot];
        }
        return distinct * 31 + hits;
    }

    public static void main(String[] args) {
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            int[] keys = randomValues(r + 1, 2000000);
            long start = System.nanoTime();
            acc = countKeys(keys, 2000000);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
