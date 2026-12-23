// Mandelbrot set: double arithmetic without memory access.
package main

import (
	"fmt"
	"time"
)

// float64() around a product keeps Go from fusing it with the addition (FMA),
// which would change the result.
func mandelbrot(size, limit int32, shift float64) int32 {
	total := int32(0)
	for py := int32(0); py < size; py++ {
		cy := float64(py)*2.0/float64(size) - 1.0
		for px := int32(0); px < size; px++ {
			cx := float64(px)*3.0/float64(size) - 2.0 + shift
			x := 0.0
			y := 0.0
			step := int32(0)
			for step < limit && float64(x*x)+float64(y*y) <= 4.0 {
				next := float64(x*x) - float64(y*y) + cx
				y = float64(2.0*x*y) + cy
				x = next
				step++
			}
			total += step
		}
	}
	return total
}

func main() {
	var acc int32
	for r := int32(0); r < 7; r++ {
		start := time.Now()
		acc = mandelbrot(512, 256, float64(r)*0.0009765625)
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
