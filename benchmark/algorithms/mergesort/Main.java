// Hand written merge sort: array reads and writes, unpredictable branches.
public class Main {
    static int[] randomValues(long seed, int count) {
        int[] values = new int[count];
        long x = seed;
        for (int i = 0; i < count; i++) {
            x = x * 48271 % 2147483647;
            values[i] = (int) x;
        }
        return values;
    }

    static void sortRange(int[] values, int[] temp, int low, int high) {
        if (high - low < 2) {
            return;
        }
        int middle = low + (high - low) / 2;
        sortRange(values, temp, low, middle);
        sortRange(values, temp, middle, high);
        int left = low;
        int right = middle;
        for (int k = low; k < high; k++) {
            if (left < middle && (right >= high || values[left] <= values[right])) {
                temp[k] = values[left];
                left = left + 1;
            } else {
                temp[k] = values[right];
                right = right + 1;
            }
        }
        for (int k = low; k < high; k++) {
            values[k] = temp[k];
        }
    }

    static int mergeSort(int[] values, int count) {
        int[] temp = new int[count];
        sortRange(values, temp, 0, count);
        int hash = 0;
        for (int i = 0; i < count; i += 1000) {
            hash = hash * 31 + values[i];
        }
        return hash;
    }

    public static void main(String[] args) {
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            int[] values = randomValues(r + 1, 1000000);
            long start = System.nanoTime();
            acc = mergeSort(values, 1000000);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
