// Recursive Fibonacci: the cost of a function call.
use std::time::Instant;

fn fib(n: i32) -> i32 {
    if n < 2 {
        return n;
    }
    fib(n - 1) + fib(n - 2)
}

fn main() {
    let mut acc: i32 = 0;
    for r in 0..7i32 {
        let start = Instant::now();
        acc = fib(35 + acc / 2000000000);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
