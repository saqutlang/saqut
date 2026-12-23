// Binary trees: allocating and releasing many small objects.
package main

import (
	"fmt"
	"time"
)

type Node struct {
	left, right *Node
}

func build(depth int32) *Node {
	node := &Node{}
	if depth > 0 {
		node.left = build(depth - 1)
		node.right = build(depth - 1)
	}
	return node
}

func count(node *Node) int32 {
	if node.left != nil && node.right != nil {
		return 1 + count(node.left) + count(node.right)
	}
	return 1
}

func run(depth, trees int32) int32 {
	total := int32(0)
	for i := int32(0); i < trees; i++ {
		tree := build(depth)
		total += count(tree)
	}
	return total
}

func main() {
	var acc int32
	for r := int32(0); r < 7; r++ {
		start := time.Now()
		acc = run(16, 20+acc/2000000000)
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
