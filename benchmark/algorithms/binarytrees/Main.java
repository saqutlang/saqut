// Binary trees: allocating and releasing many small objects.
public class Main {
    static final class Node {
        Node left;
        Node right;
    }

    static Node build(int depth) {
        Node node = new Node();
        if (depth > 0) {
            node.left = build(depth - 1);
            node.right = build(depth - 1);
        }
        return node;
    }

    static int count(Node node) {
        if (node.left != null && node.right != null) {
            return 1 + count(node.left) + count(node.right);
        }
        return 1;
    }

    static int run(int depth, int trees) {
        int total = 0;
        for (int i = 0; i < trees; i++) {
            Node tree = build(depth);
            total = total + count(tree);
        }
        return total;
    }

    public static void main(String[] args) {
        int acc = 0;
        for (int r = 0; r < 7; r++) {
            long start = System.nanoTime();
            acc = run(16, 20 + acc / 2000000000);
            long nanos = System.nanoTime() - start;
            System.out.println("round " + r + " " + acc + " " + nanos);
        }
    }
}
