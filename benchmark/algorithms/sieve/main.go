// Sieve of Eratosthenes: strided writes to an array larger than the cache.
package main

import (
	"fmt"
	"time"
)

func sieve(limit int) int32 {
	prime := make([]bool, limit+1)
	for i := range prime {
		prime[i] = true
	}
	for i := 2; i*i <= limit; i++ {
		if prime[i] {
			for j := i * i; j <= limit; j += i {
				prime[j] = false
			}
		}
	}
	count := int32(0)
	last := int32(0)
	for i := 2; i <= limit; i++ {
		if prime[i] {
			count++
			last = int32(i)
		}
	}
	return count*31 + last
}

func main() {
	var acc int32
	for r := int32(0); r < 7; r++ {
		start := time.Now()
		acc = sieve(10000000 + int(r))
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
