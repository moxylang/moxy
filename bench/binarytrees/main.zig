// binary-trees: allocate and walk many short-lived complete trees.
// std.heap.c_allocator (malloc/free), the usual pick for a program that
// allocates and frees node by node. Each tree is freed explicitly.

const std = @import("std");

const Tree = struct {
    left: ?*Tree,
    right: ?*Tree,
};

const alloc = std.heap.c_allocator;

fn make(depth: i32) *Tree {
    const t = alloc.create(Tree) catch @panic("oom");
    t.* = .{ .left = null, .right = null };
    if (depth > 0) {
        t.left = make(depth - 1);
        t.right = make(depth - 1);
    }
    return t;
}

fn check(t: *const Tree) i64 {
    const l = t.left orelse return 1;
    return 1 + check(l) + check(t.right.?);
}

fn drop(t: *Tree) void {
    if (t.left) |l| {
        drop(l);
        drop(t.right.?);
    }
    alloc.destroy(t);
}

pub fn main() !void {
    const out = std.io.getStdOut().writer();
    const min_depth: i32 = 4;
    const max_depth: i32 = 16;
    const stretch = max_depth + 1;
    const s = make(stretch);
    try out.print("stretch tree of depth {d} check: {d}\n", .{ stretch, check(s) });
    drop(s);

    const long_lived = make(max_depth);

    var d: i32 = min_depth;
    while (d <= max_depth) : (d += 4) {
        const iters: u32 = @as(u32, 1) << @intCast(max_depth - d + min_depth);
        var total: i64 = 0;
        var i: u32 = 0;
        while (i < iters) : (i += 1) {
            const t = make(d);
            total += check(t);
            drop(t);
        }
        try out.print("{d} trees of depth {d} check: {d}\n", .{ iters, d, total });
    }
    try out.print("long lived tree of depth {d} check: {d}\n", .{ max_depth, check(long_lived) });
    drop(long_lived);
}
