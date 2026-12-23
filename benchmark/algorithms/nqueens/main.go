// N queens with bit masks: recursion over a few local values.
package main

import (
	"fmt"
	"time"
)

func solve(all, columns, left, right int32) int32 {
	if columns == all {
		return 1
	}
	count := int32(0)
	free := all & ^(columns | left | right)
	for free != 0 {
		bit := free & -free
		free -= bit
		count += solve(all, columns|bit, (left|bit)<<1, (right|bit)>>1)
	}
	return count
}

func main() {
	var acc int32
	for r := int32(0); r < 7; r++ {
		start := time.Now()
		acc = solve((1<<(13+acc/2000000000))-1, 0, 0, 0)
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
