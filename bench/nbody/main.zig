// n-body: advance five bodies around the sun with a symplectic integrator.
// No allocation: bodies are a fixed array.

const std = @import("std");

const PI: f64 = 3.141592653589793;
const SOLAR_MASS: f64 = 4.0 * PI * PI;
const DAYS: f64 = 365.24;
const N = 5;

const Body = struct { x: f64, y: f64, z: f64, vx: f64, vy: f64, vz: f64, mass: f64 };

var b = [N]Body{
    .{ .x = 0, .y = 0, .z = 0, .vx = 0, .vy = 0, .vz = 0, .mass = SOLAR_MASS },
    .{
        .x = 4.84143144246472090e+00, .y = -1.16032004402742839e+00, .z = -1.03622044471123109e-01,
        .vx = 1.66007664274403694e-03 * DAYS, .vy = 7.69901118419740425e-03 * DAYS,
        .vz = -6.90460016972063023e-05 * DAYS, .mass = 9.54791938424326609e-04 * SOLAR_MASS,
    },
    .{
        .x = 8.34336671824457987e+00, .y = 4.12479856412430479e+00, .z = -4.03523417114321381e-01,
        .vx = -2.76742510726862411e-03 * DAYS, .vy = 4.99852801234917238e-03 * DAYS,
        .vz = 2.30417297573763929e-05 * DAYS, .mass = 2.85885980666130812e-04 * SOLAR_MASS,
    },
    .{
        .x = 1.28943695621391310e+01, .y = -1.51111514016986312e+01, .z = -2.23307578892655734e-01,
        .vx = 2.96460137564761618e-03 * DAYS, .vy = 2.37847173959480950e-03 * DAYS,
        .vz = -2.96589568540237556e-05 * DAYS, .mass = 4.36624404335156298e-05 * SOLAR_MASS,
    },
    .{
        .x = 1.53796971148509165e+01, .y = -2.59193146099879641e+01, .z = 1.79258772950371181e-01,
        .vx = 2.68067772490389322e-03 * DAYS, .vy = 1.62824170038242295e-03 * DAYS,
        .vz = -9.51592254519715870e-05 * DAYS, .mass = 5.15138902046611451e-05 * SOLAR_MASS,
    },
};

fn offsetMomentum() void {
    var px: f64 = 0;
    var py: f64 = 0;
    var pz: f64 = 0;
    for (b) |p| {
        px += p.vx * p.mass;
        py += p.vy * p.mass;
        pz += p.vz * p.mass;
    }
    b[0].vx = -px / SOLAR_MASS;
    b[0].vy = -py / SOLAR_MASS;
    b[0].vz = -pz / SOLAR_MASS;
}

fn energy() f64 {
    var e: f64 = 0;
    for (0..N) |i| {
        e += 0.5 * b[i].mass * (b[i].vx * b[i].vx + b[i].vy * b[i].vy + b[i].vz * b[i].vz);
        for (i + 1..N) |j| {
            const dx = b[i].x - b[j].x;
            const dy = b[i].y - b[j].y;
            const dz = b[i].z - b[j].z;
            e -= b[i].mass * b[j].mass / @sqrt(dx * dx + dy * dy + dz * dz);
        }
    }
    return e;
}

fn advance(dt: f64) void {
    for (0..N) |i| {
        for (i + 1..N) |j| {
            const dx = b[i].x - b[j].x;
            const dy = b[i].y - b[j].y;
            const dz = b[i].z - b[j].z;
            const d2 = dx * dx + dy * dy + dz * dz;
            const mag = dt / (d2 * @sqrt(d2));
            b[i].vx -= dx * b[j].mass * mag;
            b[i].vy -= dy * b[j].mass * mag;
            b[i].vz -= dz * b[j].mass * mag;
            b[j].vx += dx * b[i].mass * mag;
            b[j].vy += dy * b[i].mass * mag;
            b[j].vz += dz * b[i].mass * mag;
        }
    }
    for (&b) |*p| {
        p.x += dt * p.vx;
        p.y += dt * p.vy;
        p.z += dt * p.vz;
    }
}

pub fn main() !void {
    const out = std.io.getStdOut().writer();
    offsetMomentum();
    try out.print("{d:.9}\n", .{energy()});
    var i: u32 = 0;
    while (i < 5_000_000) : (i += 1) advance(0.01);
    try out.print("{d:.9}\n", .{energy()});
}
