// Hand written open addressing hash table: random memory access.
use std::time::Instant;

fn random_values(seed: i64, count: usize) -> Vec<i32> {
    let mut values = vec![0; count];
    let mut x = seed;
    for i in 0..count {
        x = x * 48271 % 2147483647;
        values[i] = (x % 4000000) as i32 + 1;
    }
    values
}

fn find_slot(table: &[i32], key: i32, mask: usize) -> usize {
    let mut slot = key.wrapping_mul(-1640531527) as usize & mask;
    while table[slot] != 0 && table[slot] != key {
        slot = (slot + 1) & mask;
    }
    slot
}

fn count_keys(keys: &[i32], count: usize) -> i32 {
    let mask = 4194304 - 1;
    let mut table = vec![0i32; mask + 1];
    let mut counts = vec![0i32; mask + 1];
    let mut distinct = 0;
    for i in 0..count {
        let slot = find_slot(&table, keys[i], mask);
        if table[slot] == 0 {
            table[slot] = keys[i];
            distinct += 1;
        }
        counts[slot] += 1;
    }
    let mut hits = 0;
    for i in 0..count {
        let slot = find_slot(&table, keys[i] + (i & 1) as i32, mask);
        hits += counts[slot];
    }
    distinct * 31 + hits
}

fn main() {
    for r in 0..7i32 {
        let keys = random_values((r + 1) as i64, 2000000);
        let start = Instant::now();
        let acc = count_keys(&keys, 2000000);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
