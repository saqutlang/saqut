// Five bodies under gravity: double arithmetic on the fields of a few objects.
use std::time::Instant;

struct Body {
    x: f64,
    y: f64,
    z: f64,
    vx: f64,
    vy: f64,
    vz: f64,
    mass: f64,
}

fn advance(bodies: &mut [Body], steps: i32) {
    for _ in 0..steps {
        for i in 0..5 {
            let (head, rest) = bodies.split_at_mut(i + 1);
            let a = &mut head[i];
            for b in rest {
                let dx = a.x - b.x;
                let dy = a.y - b.y;
                let dz = a.z - b.z;
                let square = dx * dx + dy * dy + dz * dz;
                let pull = 0.01 / (square * square.sqrt());
                a.vx -= dx * b.mass * pull;
                a.vy -= dy * b.mass * pull;
                a.vz -= dz * b.mass * pull;
                b.vx += dx * a.mass * pull;
                b.vy += dy * a.mass * pull;
                b.vz += dz * a.mass * pull;
            }
        }
        for a in bodies.iter_mut() {
            a.x += 0.01 * a.vx;
            a.y += 0.01 * a.vy;
            a.z += 0.01 * a.vz;
        }
    }
}

fn positions(bodies: &[Body]) -> f64 {
    let mut sum = 0.0;
    for a in bodies {
        sum = sum + a.x + a.y + a.z;
    }
    sum
}

fn simulate(bodies: &mut [Body], steps: i32) -> i32 {
    advance(bodies, steps);
    (positions(bodies) * 1000000.0) as i32
}

fn main() {
    let mut bodies = vec![
        Body { x: 0.0, y: 0.0, z: 0.0, vx: 0.0, vy: 0.0, vz: 0.0, mass: 39.47841760435743 },
        Body { x: 4.84143144246472090, y: -1.16032004402742839, z: -0.103622044471123109, vx: 0.606326392995832, vy: 2.81198684491626, vz: -0.02521836165988763, mass: 0.03769367487038949 },
        Body { x: 8.34336671824457987, y: 4.12479856412430479, z: -0.403523417114321381, vx: -1.0107743461787924, vy: 1.8256623712304119, vz: 0.008415761376584154, mass: 0.011286326131968767 },
        Body { x: 12.8943695621391310, y: -15.1111514016986312, z: -0.223307578892655734, vx: 1.0827910064415354, vy: 0.8687130181696082, vz: -0.010832637401363636, mass: 0.0017237240570597112 },
        Body { x: 15.3796971148509165, y: -25.9193146099879641, z: 0.179258772950371181, vx: 0.979090732243898, vy: 0.5946989986476762, vz: -0.034755955504078104, mass: 0.0020336868699246304 },
    ];
    for r in 0..7i32 {
        let start = Instant::now();
        let acc = simulate(&mut bodies, 500000);
        let nanos = start.elapsed().as_nanos();
        println!("round {} {} {}", r, acc, nanos);
    }
}
