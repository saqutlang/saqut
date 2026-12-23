// Hand written merge sort: array reads and writes, unpredictable branches.
use std::time::Instant;

fn random_values(seed: i64, count: usize) -> Vec<i32> {
    let mut values = vec![0; count];
    let mut x = seed;
    for i in 0..count {
        x = x * 48271 % 2147483647;
        values[i] = x as i32;
    }
    values
}

fn sort_range(values: &mut [i32], temp: &mut [i32], low: usize, high: usize) {
    if high - low < 2 {
        return;
    }
    let middle = low + (high - low) / 2;
    sort_range(values, temp, low, middle);
    sort_range(values, temp, middle, high);
    let mut left = low;
    let mut right = middle;
    for k in low..high {
        if left < middle && (right >= high || values[left] <= values[right]) {
            temp[k] = values[left];
            left += 1;
        } else {
            temp[k] = values[right];
            right += 1;
        }
    }
    for k in low..high {
        values[k] = temp[k];
    }
}

fn merge_sort(values: &mut [i32], count: usize) -> i32 {
    let mut temp = vec![0; count];
    sort_range(values, &mut temp, 0, count);
    let mut hash = 0i32;
    for i in (0..count).step_by(1000) {
        hash = hash.wrapping_mul(31).wrapping_add(values[i]);
    }
    hash
}

fn main() {
    for r in 0..7i32 {
        let mut values = random_values((r + 1) as i64, 1000000);
        let start = Instant::now();
        let acc = merge_sort(&mut values, 1000000);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
