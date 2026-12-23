// Five bodies under gravity: double arithmetic on the fields of a few objects.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <vector>

struct Body {
    double x, y, z, vx, vy, vz, mass;
};

static void advance(std::vector<Body>& bodies, int32_t steps) {
    for (int32_t step = 0; step < steps; step++) {
        for (int32_t i = 0; i < 5; i++) {
            Body& a = bodies[i];
            for (int32_t j = i + 1; j < 5; j++) {
                Body& b = bodies[j];
                double dx = a.x - b.x;
                double dy = a.y - b.y;
                double dz = a.z - b.z;
                double square = dx * dx + dy * dy + dz * dz;
                double pull = 0.01 / (square * std::sqrt(square));
                a.vx = a.vx - dx * b.mass * pull;
                a.vy = a.vy - dy * b.mass * pull;
                a.vz = a.vz - dz * b.mass * pull;
                b.vx = b.vx + dx * a.mass * pull;
                b.vy = b.vy + dy * a.mass * pull;
                b.vz = b.vz + dz * a.mass * pull;
            }
        }
        for (int32_t i = 0; i < 5; i++) {
            Body& a = bodies[i];
            a.x = a.x + 0.01 * a.vx;
            a.y = a.y + 0.01 * a.vy;
            a.z = a.z + 0.01 * a.vz;
        }
    }
}

static double positions(const std::vector<Body>& bodies) {
    double sum = 0.0;
    for (int32_t i = 0; i < 5; i++) {
        const Body& a = bodies[i];
        sum = sum + a.x + a.y + a.z;
    }
    return sum;
}

static int32_t simulate(std::vector<Body>& bodies, int32_t steps) {
    advance(bodies, steps);
    return static_cast<int32_t>(positions(bodies) * 1000000.0);
}

int main() {
    std::vector<Body> bodies = {
        {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.47841760435743},
        {4.84143144246472090, -1.16032004402742839, -0.103622044471123109, 0.606326392995832, 2.81198684491626, -0.02521836165988763, 0.03769367487038949},
        {8.34336671824457987, 4.12479856412430479, -0.403523417114321381, -1.0107743461787924, 1.8256623712304119, 0.008415761376584154, 0.011286326131968767},
        {12.8943695621391310, -15.1111514016986312, -0.223307578892655734, 1.0827910064415354, 0.8687130181696082, -0.010832637401363636, 0.0017237240570597112},
        {15.3796971148509165, -25.9193146099879641, 0.179258772950371181, 0.979090732243898, 0.5946989986476762, -0.034755955504078104, 0.0020336868699246304}
    };
    int32_t acc = 0;
    for (int32_t r = 0; r < 7; r++) {
        auto start = std::chrono::steady_clock::now();
        acc = simulate(bodies, 500000);
        auto stop = std::chrono::steady_clock::now();
        long long nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
        std::printf("round %d %d %lld\n", r, acc, nanos);
    }
    return 0;
}
