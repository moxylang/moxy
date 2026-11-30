// JSON round trip: build a document, serialize it, parse it back, serialize again, compare.
// Minimal JSON: no whitespace, no string escapes, integer numbers only.
// Allocator: an ArenaAllocator over c_allocator for each tree, released in one call per
// round, which is how Zig code usually handles a tree that lives and dies together.
// This is cheaper than the per-node malloc/free the C and Moxy versions do.

const std = @import("std");

const Json = union(enum) {
    null,
    t,
    f,
    num: i64,
    str: []const u8,
    arr: std.ArrayListUnmanaged(Json),
    obj: std.ArrayListUnmanaged(Member),
};

const Member = struct { key: []const u8, val: Json };

const Error = std.mem.Allocator.Error || std.fmt.BufPrintError;

fn record(a: std.mem.Allocator, i: i64) Error!Json {
    var tags: std.ArrayListUnmanaged(Json) = .{};
    var t: i64 = 0;
    while (t <= @mod(i, 5)) : (t += 1) {
        try tags.append(a, .{ .str = try std.fmt.allocPrint(a, "tag{d}", .{@mod(i + t, 17)}) });
    }
    var meta: std.ArrayListUnmanaged(Member) = .{};
    try meta.append(a, .{ .key = "x", .val = .null });
    try meta.append(a, .{ .key = "y", .val = .{ .num = @mod(i * 31, 1000) } });

    var obj: std.ArrayListUnmanaged(Member) = .{};
    try obj.append(a, .{ .key = "id", .val = .{ .num = i } });
    try obj.append(a, .{ .key = "name", .val = .{ .str = try std.fmt.allocPrint(a, "item number {d}", .{i}) } });
    try obj.append(a, .{ .key = "ok", .val = if (@mod(i, 3) == 0) .t else .f });
    try obj.append(a, .{ .key = "score", .val = .{ .num = i * 7 - 1000 } });
    try obj.append(a, .{ .key = "tags", .val = .{ .arr = tags } });
    try obj.append(a, .{ .key = "meta", .val = .{ .obj = meta } });
    return .{ .obj = obj };
}

fn write(j: Json, out: *std.ArrayList(u8)) !void {
    const w = out.writer();
    switch (j) {
        .null => try out.appendSlice("null"),
        .t => try out.appendSlice("true"),
        .f => try out.appendSlice("false"),
        .num => |n| try w.print("{d}", .{n}),
        .str => |s| {
            try out.append('"');
            try out.appendSlice(s);
            try out.append('"');
        },
        .arr => |items| {
            try out.append('[');
            for (items.items, 0..) |v, i| {
                if (i > 0) try out.append(',');
                try write(v, out);
            }
            try out.append(']');
        },
        .obj => |items| {
            try out.append('{');
            for (items.items, 0..) |m, i| {
                if (i > 0) try out.append(',');
                try out.append('"');
                try out.appendSlice(m.key);
                try out.appendSlice("\":");
                try write(m.val, out);
            }
            try out.append('}');
        },
    }
}

const Parser = struct {
    a: std.mem.Allocator,
    src: []const u8,
    pos: usize = 0,

    fn quoted(self: *Parser) []const u8 {
        self.pos += 1;
        const start = self.pos;
        while (self.src[self.pos] != '"') self.pos += 1;
        const s = self.src[start..self.pos];
        self.pos += 1;
        return s;
    }

    fn value(self: *Parser) std.mem.Allocator.Error!Json {
        const c = self.src[self.pos];
        switch (c) {
            'n' => {
                self.pos += 4;
                return .null;
            },
            't' => {
                self.pos += 4;
                return .t;
            },
            'f' => {
                self.pos += 5;
                return .f;
            },
            '"' => return .{ .str = try self.a.dupe(u8, self.quoted()) },
            '[' => {
                var items: std.ArrayListUnmanaged(Json) = .{};
                self.pos += 1;
                if (self.src[self.pos] == ']') {
                    self.pos += 1;
                    return .{ .arr = items };
                }
                while (true) {
                    try items.append(self.a, try self.value());
                    const d = self.src[self.pos];
                    self.pos += 1;
                    if (d == ']') break;
                }
                return .{ .arr = items };
            },
            '{' => {
                var items: std.ArrayListUnmanaged(Member) = .{};
                self.pos += 1;
                if (self.src[self.pos] == '}') {
                    self.pos += 1;
                    return .{ .obj = items };
                }
                while (true) {
                    const k = try self.a.dupe(u8, self.quoted());
                    self.pos += 1;
                    try items.append(self.a, .{ .key = k, .val = try self.value() });
                    const d = self.src[self.pos];
                    self.pos += 1;
                    if (d == '}') break;
                }
                return .{ .obj = items };
            },
            else => {
                var sign: i64 = 1;
                if (c == '-') {
                    sign = -1;
                    self.pos += 1;
                }
                var n: i64 = 0;
                while (self.pos < self.src.len and self.src[self.pos] >= '0' and self.src[self.pos] <= '9') {
                    n = n * 10 + (self.src[self.pos] - '0');
                    self.pos += 1;
                }
                return .{ .num = sign * n };
            },
        }
    }
};

pub fn main() !void {
    const base = std.heap.c_allocator;

    var first = std.ArrayList(u8).init(base);
    defer first.deinit();
    {
        var arena = std.heap.ArenaAllocator.init(base);
        defer arena.deinit();
        const a = arena.allocator();
        var doc: std.ArrayListUnmanaged(Json) = .{};
        var i: i64 = 0;
        while (i < 2000) : (i += 1) try doc.append(a, try record(a, i));
        try write(.{ .arr = doc }, &first);
    }

    var bytes: usize = 0;
    var same = true;
    var again = std.ArrayList(u8).init(base);
    defer again.deinit();
    for (0..40) |_| {
        var arena = std.heap.ArenaAllocator.init(base);
        defer arena.deinit();
        var p = Parser{ .a = arena.allocator(), .src = first.items };
        const back = try p.value();
        again.clearRetainingCapacity();
        try write(back, &again);
        bytes += again.items.len;
        if (!std.mem.eql(u8, again.items, first.items)) same = false;
    }
    try std.io.getStdOut().writer().print("bytes {d} roundtrip {s}\n", .{ bytes, if (same) "ok" else "MISMATCH" });
}
