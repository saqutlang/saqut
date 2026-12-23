// Five bodies under gravity: double arithmetic on the fields of a few objects.
package main

import (
	"fmt"
	"math"
	"time"
)

type Body struct {
	x, y, z, vx, vy, vz, mass float64
}

// float64() around a product keeps Go from fusing it with the addition (FMA),
// which would change the result.
func advance(bodies []Body, steps int32) {
	for step := int32(0); step < steps; step++ {
		for i := 0; i < 5; i++ {
			a := &bodies[i]
			for j := i + 1; j < 5; j++ {
				b := &bodies[j]
				dx := a.x - b.x
				dy := a.y - b.y
				dz := a.z - b.z
				square := float64(dx*dx) + float64(dy*dy) + float64(dz*dz)
				pull := 0.01 / (square * math.Sqrt(square))
				a.vx -= float64(dx * b.mass * pull)
				a.vy -= float64(dy * b.mass * pull)
				a.vz -= float64(dz * b.mass * pull)
				b.vx += float64(dx * a.mass * pull)
				b.vy += float64(dy * a.mass * pull)
				b.vz += float64(dz * a.mass * pull)
			}
		}
		for i := 0; i < 5; i++ {
			a := &bodies[i]
			a.x += float64(0.01 * a.vx)
			a.y += float64(0.01 * a.vy)
			a.z += float64(0.01 * a.vz)
		}
	}
}

func positions(bodies []Body) float64 {
	sum := 0.0
	for i := 0; i < 5; i++ {
		a := &bodies[i]
		sum = sum + a.x + a.y + a.z
	}
	return sum
}

func simulate(bodies []Body, steps int32) int32 {
	advance(bodies, steps)
	return int32(positions(bodies) * 1000000.0)
}

func main() {
	bodies := []Body{
		{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.47841760435743},
		{4.84143144246472090, -1.16032004402742839, -0.103622044471123109, 0.606326392995832, 2.81198684491626, -0.02521836165988763, 0.03769367487038949},
		{8.34336671824457987, 4.12479856412430479, -0.403523417114321381, -1.0107743461787924, 1.8256623712304119, 0.008415761376584154, 0.011286326131968767},
		{12.8943695621391310, -15.1111514016986312, -0.223307578892655734, 1.0827910064415354, 0.8687130181696082, -0.010832637401363636, 0.0017237240570597112},
		{15.3796971148509165, -25.9193146099879641, 0.179258772950371181, 0.979090732243898, 0.5946989986476762, -0.034755955504078104, 0.0020336868699246304},
	}
	var acc int32
	for r := int32(0); r < 7; r++ {
		start := time.Now()
		acc = simulate(bodies, 500000)
		nanos := time.Since(start).Nanoseconds()
		fmt.Println("round", r, acc, nanos)
	}
}
