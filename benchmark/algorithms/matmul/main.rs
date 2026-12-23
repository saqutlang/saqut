// Matrix multiplication: sequential array access, a loop that suits SIMD.
use std::time::Instant;

fn matrix(n: usize, step: usize) -> Vec<f64> {
    let mut m = vec![0.0; n * n];
    for i in 0..n * n {
        m[i] = (i * step % 10) as f64 * 0.5;
    }
    m
}

fn multiply(a: &[f64], b: &[f64], n: usize) -> i32 {
    let mut c = vec![0.0; n * n];
    for i in 0..n {
        for k in 0..n {
            let factor = a[i * n + k];
            for j in 0..n {
                c[i * n + j] += factor * b[k * n + j];
            }
        }
    }
    let mut sum = 0.0;
    for i in 0..n * n {
        sum += c[i];
    }
    sum as i32
}

fn main() {
    let n = 400;
    let mut a = matrix(n, 7);
    let b = matrix(n, 3);
    for r in 0..7i32 {
        a[r as usize] = r as f64;
        let start = Instant::now();
        let acc = multiply(&a, &b, n);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
