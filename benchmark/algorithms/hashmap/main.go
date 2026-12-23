// Hand written open addressing hash table: random memory access.
package main

import (
	"fmt"
	"time"
)

func randomValues(seed int64, count int) []int32 {
	values := make([]int32, count)
	x := seed
	for i := 0; i < count; i++ {
		x = x * 48271 % 2147483647
		values[i] = int32(x%4000000) + 1
	}
	return values
}

func findSlot(table []int32, key, mask int32) int32 {
	slot := (key * -1640531527) & mask
	for table[slot] != 0 && table[slot] != key {
		slot = (slot + 1) & mask
	}
	return slot
}

func countKeys(keys []int32, count int) int32 {
	mask := int32(4194304 - 1)
	table := make([]int32, mask+1)
	counts := make([]int32, mask+1)
	distinct := int32(0)
	for i := 0; i < count; i++ {
		slot := findSlot(table, keys[i], mask)
		if table[slot] == 0 {
			table[slot] = keys[i]
			distinct++
		}
		counts[slot]++
	}
	hits := int32(0)
	for i := 0; i < count; i++ {
		slot := findSlot(table, keys[i]+int32(i&1), mask)
		hits += counts[slot]
	}
	return distinct*31 + hits
}

func main() {
	var acc int32
	for r := int32(0); r < 7; r++ {
		keys := randomValues(int64(r+1), 2000000)
		start := time.Now()
		acc = countKeys(keys, 2000000)
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
