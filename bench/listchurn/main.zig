// linked-list churn: build, reverse, sum and drop lists of nodes, again and again.
// std.heap.c_allocator: one malloc and one free per node, the same as the C version.

const std = @import("std");

const Node = struct {
    value: i64,
    next: ?*Node,
};

const alloc = std.heap.c_allocator;

fn build(n: i64, seed: i64) ?*Node {
    var head: ?*Node = null;
    var i: i64 = 0;
    while (i < n) : (i += 1) {
        const node = alloc.create(Node) catch @panic("oom");
        node.* = .{ .value = seed + i, .next = head };
        head = node;
    }
    return head;
}

fn reverse(head: ?*Node) ?*Node {
    var prev: ?*Node = null;
    var cur = head;
    while (cur) |n| {
        const nxt = n.next;
        n.next = prev;
        prev = n;
        cur = nxt;
    }
    return prev;
}

fn sum(head: ?*Node) i64 {
    var total: i64 = 0;
    var cur = head;
    while (cur) |n| : (cur = n.next) total += n.value;
    return total;
}

fn drop(head: ?*Node) void {
    var cur = head;
    while (cur) |n| {
        cur = n.next;
        alloc.destroy(n);
    }
}

pub fn main() !void {
    var checksum: i64 = 0;
    var round: i64 = 0;
    while (round < 400) : (round += 1) {
        const list = reverse(build(10000, round));
        checksum += @mod(sum(list), 1000003);
        drop(list);
    }
    try std.io.getStdOut().writer().print("checksum {d}\n", .{checksum});
}
