// Matrix multiplication: sequential array access, a loop that suits SIMD.
package main

import (
	"fmt"
	"time"
)

func matrix(n, step int) []float64 {
	m := make([]float64, n*n)
	for i := 0; i < n*n; i++ {
		m[i] = float64(i*step%10) * 0.5
	}
	return m
}

// float64() around the product keeps Go from fusing it with the addition (FMA).
func multiply(a, b []float64, n int) int32 {
	c := make([]float64, n*n)
	for i := 0; i < n; i++ {
		for k := 0; k < n; k++ {
			factor := a[i*n+k]
			for j := 0; j < n; j++ {
				c[i*n+j] += float64(factor * b[k*n+j])
			}
		}
	}
	sum := 0.0
	for i := 0; i < n*n; i++ {
		sum += c[i]
	}
	return int32(sum)
}

func main() {
	n := 400
	a := matrix(n, 7)
	b := matrix(n, 3)
	var acc int32
	for r := int32(0); r < 7; r++ {
		a[r] = float64(r)
		start := time.Now()
		acc = multiply(a, b, n)
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
