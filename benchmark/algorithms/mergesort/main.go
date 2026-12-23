// Hand written merge sort: array reads and writes, unpredictable branches.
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
		values[i] = int32(x)
	}
	return values
}

func sortRange(values, temp []int32, low, high int) {
	if high-low < 2 {
		return
	}
	middle := low + (high-low)/2
	sortRange(values, temp, low, middle)
	sortRange(values, temp, middle, high)
	left := low
	right := middle
	for k := low; k < high; k++ {
		if left < middle && (right >= high || values[left] <= values[right]) {
			temp[k] = values[left]
			left++
		} else {
			temp[k] = values[right]
			right++
		}
	}
	for k := low; k < high; k++ {
		values[k] = temp[k]
	}
}

func mergeSort(values []int32, count int) int32 {
	temp := make([]int32, count)
	sortRange(values, temp, 0, count)
	hash := int32(0)
	for i := 0; i < count; i += 1000 {
		hash = hash*31 + values[i]
	}
	return hash
}

func main() {
	var acc int32
	for r := int32(0); r < 7; r++ {
		values := randomValues(int64(r+1), 1000000)
		start := time.Now()
		acc = mergeSort(values, 1000000)
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
