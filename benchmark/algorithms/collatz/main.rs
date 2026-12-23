// The longest Collatz chain: 64 bit integer arithmetic and branches.
use std::time::Instant;

fn collatz(first: i32, count: i32) -> i32 {
    let mut best = 0i32;
    let mut best_length = 0i32;
    for i in 0..count {
        let mut n = (first + i) as i64;
        let mut length = 1i32;
        while n != 1 {
            if n % 2 == 0 {
                n = n / 2;
            } else {
                n = 3 * n + 1;
            }
            length += 1;
        }
        if length > best_length {
            best_length = length;
            best = first + i;
        }
    }
    best * 31 + best_length
}

fn main() {
    for r in 0..7i32 {
        let start = Instant::now();
        let acc = collatz(r * 300000 + 1, 300000);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
