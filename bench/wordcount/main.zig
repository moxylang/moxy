// word count: build a text of skewed pseudo-random words, split it, count with a hash table.
// Allocator: std.heap.c_allocator. std.StringHashMap(i64) keyed by slices into the text
// (Wyhash, the default).

const std = @import("std");

fn next(x: i64) i64 {
    return (x * 1103515245 + 12345) & 0x7fffffff;
}

pub fn main() !void {
    const alloc = std.heap.c_allocator;
    const n: usize = 500_000;
    var x: i64 = 42;
    var text = try std.ArrayList(u8).initCapacity(alloc, n * 12 + 16);
    defer text.deinit();
    const w = text.writer();
    for (0..n) |i| {
        x = next(x);
        const a = @mod(x >> 8, 20000);
        const id = @divTrunc(a * a, 20000);
        if (i > 0) try text.append(' ');
        try w.print("w{d}", .{id});
    }

    var counts = std.StringHashMap(i64).init(alloc);
    defer counts.deinit();
    var it = std.mem.splitScalar(u8, text.items, ' ');
    while (it.next()) |word| {
        const e = try counts.getOrPut(word);
        if (!e.found_existing) e.value_ptr.* = 0;
        e.value_ptr.* += 1;
    }

    var total: i64 = 0;
    var best: i64 = 0;
    var sumsq: i64 = 0;
    var vs = counts.valueIterator();
    while (vs.next()) |v| {
        total += v.*;
        best = @max(best, v.*);
        sumsq += v.* * v.*;
    }
    try std.io.getStdOut().writer().print("words {d} distinct {d} max {d} sumsq {d}\n", .{ total, counts.count(), best, sumsq });
}
