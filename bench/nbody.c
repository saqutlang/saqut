// C twin of nbody.sqt: five bodies under gravity.
// Build: cc -O3 bench/nbody.c -lm -o nbody_c
#include <stdint.h>
#include <stdio.h>
#include <math.h>

typedef struct {
    double x, y, z, vx, vy, vz, mass;
} Body;

static void advance(Body *bodies, int32_t steps) {
    for (int32_t step = 0; step < steps; step++) {
        for (int32_t i = 0; i < 5; i++) {
            Body *ap = &bodies[i];
            for (int32_t j = i + 1; j < 5; j++) {
                Body *bp = &bodies[j];
                double dx = ap->x - bp->x;
                double dy = ap->y - bp->y;
                double dz = ap->z - bp->z;
                double square = dx * dx + dy * dy + dz * dz;
                double pull = 0.01 / (square * sqrt(square));
                ap->vx = ap->vx - dx * bp->mass * pull;
                ap->vy = ap->vy - dy * bp->mass * pull;
                ap->vz = ap->vz - dz * bp->mass * pull;
                bp->vx = bp->vx + dx * ap->mass * pull;
                bp->vy = bp->vy + dy * ap->mass * pull;
                bp->vz = bp->vz + dz * ap->mass * pull;
            }
        }
        for (int32_t i = 0; i < 5; i++) {
            Body *ap = &bodies[i];
            ap->x = ap->x + 0.01 * ap->vx;
            ap->y = ap->y + 0.01 * ap->vy;
            ap->z = ap->z + 0.01 * ap->vz;
        }
    }
}

static double positions(const Body *bodies) {
    double sum = 0.0;
    for (int32_t i = 0; i < 5; i++) {
        const Body *ap = &bodies[i];
        sum = sum + ap->x + ap->y + ap->z;
    }
    return sum;
}

static int32_t simulate(Body *bodies, int32_t steps) {
    advance(bodies, steps);
    return (int32_t)(positions(bodies) * 1000000.0);
}

int main(void) {
    Body bodies[5] = {
        {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.47841760435743},
        {4.84143144246472090, -1.16032004402742839, -0.103622044471123109, 0.606326392995832, 2.81198684491626, -0.02521836165988763, 0.03769367487038949},
        {8.34336671824457987, 4.12479856412430479, -0.403523417114321381, -1.0107743461787924, 1.8256623712304119, 0.008415761376584154, 0.011286326131968767},
        {12.8943695621391310, -15.1111514016986312, -0.223307578892655734, 1.0827910064415354, 0.8687130181696082, -0.010832637401363636, 0.0017237240570597112},
        {15.3796971148509165, -25.9193146099879641, 0.179258772950371181, 0.979090732243898, 0.5946989986476762, -0.034755955504078104, 0.0020336868699246304}
    };
    printf("%d\n", simulate(bodies, 3500000));
    return 0;
}
