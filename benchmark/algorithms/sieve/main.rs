// Sieve of Eratosthenes: strided writes to an array larger than the cache.
use std::time::Instant;

fn sieve(limit: usize) -> i32 {
    let mut prime = vec![true; limit + 1];
    let mut i = 2;
    while i * i <= limit {
        if prime[i] {
            let mut j = i * i;
            while j <= limit {
                prime[j] = false;
                j += i;
            }
        }
        i += 1;
    }
    let mut count = 0;
    let mut last = 0;
    for i in 2..=limit {
        if prime[i] {
            count += 1;
            last = i as i32;
        }
    }
    count * 31 + last
}

fn main() {
    for r in 0..7i32 {
        let start = Instant::now();
        let acc = sieve(10000000 + r as usize);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
