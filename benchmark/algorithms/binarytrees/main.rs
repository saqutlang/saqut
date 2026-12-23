// Binary trees: allocating and releasing many small objects.
use std::time::Instant;

struct Node {
    left: Option<Box<Node>>,
    right: Option<Box<Node>>,
}

fn build(depth: i32) -> Box<Node> {
    let mut node = Box::new(Node { left: None, right: None });
    if depth > 0 {
        node.left = Some(build(depth - 1));
        node.right = Some(build(depth - 1));
    }
    node
}

fn count(node: &Node) -> i32 {
    match (&node.left, &node.right) {
        (Some(left), Some(right)) => 1 + count(left) + count(right),
        _ => 1,
    }
}

fn run(depth: i32, trees: i32) -> i32 {
    let mut total = 0;
    for _ in 0..trees {
        let tree = build(depth);
        total += count(&tree);
    }
    total
}

fn main() {
    let mut acc: i32 = 0;
    for r in 0..7i32 {
        let start = Instant::now();
        acc = run(16, 20 + acc / 2000000000);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
