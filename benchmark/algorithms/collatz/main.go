// The longest Collatz chain: 64 bit integer arithmetic and branches.
package main

import (
	"fmt"
	"time"
)

func collatz(first, count int32) int32 {
	best := int32(0)
	bestLength := int32(0)
	for i := int32(0); i < count; i++ {
		n := int64(first + i)
		length := int32(1)
		for n != 1 {
			if n%2 == 0 {
				n = n / 2
			} else {
				n = 3*n + 1
			}
			length++
		}
		if length > bestLength {
			bestLength = length
			best = first + i
		}
	}
	return best*31 + bestLength
}

func main() {
	var acc int32
	for r := int32(0); r < 7; r++ {
		start := time.Now()
		acc = collatz(r*300000+1, 300000)
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
