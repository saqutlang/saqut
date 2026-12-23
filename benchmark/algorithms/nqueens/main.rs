// N queens with bit masks: recursion over a few local values.
use std::time::Instant;

fn solve(all: i32, columns: i32, left: i32, right: i32) -> i32 {
    if columns == all {
        return 1;
    }
    let mut count = 0;
    let mut free = all & !(columns | left | right);
    while free != 0 {
        let bit = free & -free;
        free -= bit;
        count += solve(all, columns | bit, (left | bit) << 1, (right | bit) >> 1);
    }
    count
}

fn main() {
    let mut acc: i32 = 0;
    for r in 0..7i32 {
        let start = Instant::now();
        acc = solve((1 << (13 + acc / 2000000000)) - 1, 0, 0, 0);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
