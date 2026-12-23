// Mandelbrot set: double arithmetic without memory access.
use std::time::Instant;

fn mandelbrot(size: i32, limit: i32, shift: f64) -> i32 {
    let mut total = 0;
    for py in 0..size {
        let cy = py as f64 * 2.0 / size as f64 - 1.0;
        for px in 0..size {
            let cx = px as f64 * 3.0 / size as f64 - 2.0 + shift;
            let mut x = 0.0;
            let mut y = 0.0;
            let mut step = 0;
            while step < limit && x * x + y * y <= 4.0 {
                let next = x * x - y * y + cx;
                y = 2.0 * x * y + cy;
                x = next;
                step += 1;
            }
            total += step;
        }
    }
    total
}

fn main() {
    for r in 0..7i32 {
        let start = Instant::now();
        let acc = mandelbrot(512, 256, r as f64 * 0.0009765625);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
