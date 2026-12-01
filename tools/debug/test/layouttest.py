"""Unit tests for layout.py against hand-built runtime structures (no debugger needed).
    python3 test/layouttest.py
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import layout as L  # noqa: E402


class Heap:
    """A flat fake address space starting at 0x1000."""

    def __init__(self):
        self.base = 0x1000
        self.buf = bytearray()

    def alloc(self, data, align=8):
        while len(self.buf) % align:
            self.buf.append(0)
        addr = self.base + len(self.buf)
        self.buf += data
        return addr

    def cstr(self, s):
        return self.alloc(s.encode() + b"\0", 1)

    def string(self, s):
        raw = s.encode()
        addr = self.alloc(struct.pack("<qq", 1, len(raw)) + raw + b"\0")
        return addr + 16

    def vw(self, size, name):
        return self.alloc(struct.pack("<Q", size) + b"\0" * 48 + struct.pack("<Q", self.cstr(name)))

    def read(self, addr, n):
        off = addr - self.base
        if off < 0 or off + n > len(self.buf):
            raise MemoryError("bad read 0x%x" % addr)
        return bytes(self.buf[off:off + n])


failures = 0


def check(got, want, what):
    global failures
    if got != want:
        failures += 1
        print("FAIL %s\n  got  %r\n  want %r" % (what, got, want))


h = Heap()
check(L.read_string(h, h.string("hello")), "hello", "string")
check(L.read_string(h, h.string("")), "", "empty string")
check(L.read_string(h, 0), None, "null string")
check(L.quote('a"b\n\tc\\'), '"a\\"b\\n\\tc\\\\"', "quote")
check(L.quote("'", "'"), "'\\''", "quote char")

# int list [7, 8, 9]
data = h.alloc(struct.pack("<3i", 7, 8, 9))
vwint = h.vw(4, "int")
lst = h.alloc(struct.pack("<qqqqQQ", 1, 0, 3, 4, vwint, data))
info = L.read_list(h, lst)
check((info.len, info.elem_size, info.elem_name), (3, 4, "int"), "list header")
check([L.prim_text("int", h.read(info.at(i), 4)) for i in range(info.len)], ["7", "8", "9"], "list elements")
check(L.read_list(h, 0).len, 0, "null list is empty")

# map {"a": 1, "b": 2} with one removed entry between
vwstr = h.vw(8, "string")
esize = 16 + 8 + 4 + 4  # header, key slot, value slot (aligned to 8) -> 16 + 8 + 8
esize = 32
entries = bytearray()
for key, val, live in (("a", 1, 1), ("gone", 0, 0), ("b", 2, 1)):
    e = struct.pack("<Qq", 0, live) + struct.pack("<Q", h.string(key)) + struct.pack("<i", val) + b"\0\0\0\0"
    assert len(e) == esize
    entries += e
ent = h.alloc(bytes(entries))
mp = h.alloc(struct.pack("<qqqq", 1, 2, 3, 8) + struct.pack("<QQQQQQ", vwstr, vwint, 16, 24, esize, ent) + b"\0" * 24)
minfo = L.read_map(h, mp)
check((minfo.len, minfo.count, minfo.kname, minfo.vname), (2, 3, "string", "int"), "map header")
pairs = minfo.live(h)
check([(L.read_string(h, L.u64(h, k)), L.prim_text("int", h.read(v, 4))) for k, v in pairs], [("a", "1"), ("b", "2")], "live entries skip removed")

# optionals: int? [Some(5), None] in a list, the value after the tag
odata = h.alloc(b"\1\0\0\0" + struct.pack("<i", 5) + b"\0" * 8)
check(L.opt_inner_name("int?"), "int", "optional element name")
check(L.opt_inner_name("int[]?"), "list", "optional list")
check(L.opt_inner_name("int"), None, "not an optional")
check((L.opt_c_name("string"), L.opt_c_name("geo::Kind")), ("mxy_opt_str", "mxy_opt_geo__Kind"), "optional C names")
check(L.prim_size("int"), 4, "int size")
some = L.opt_value(h, odata, 8, 4)
check(L.prim_text("int", h.read(some, 4)) if some else None, "5", "optional with a value")
check(L.opt_value(h, odata + 8, 8, 4), None, "null optional")

# primitives
check(L.prim_text("bool", b"\1"), "true", "bool")
check(L.prim_text("char", b"x"), "'x'", "char nested")
check(L.prim_text("double", struct.pack("<d", 3.0)), "3.0", "double prints a trailing .0")
check(L.prim_text("double", struct.pack("<d", 0.1)), "0.1", "double shortest")
check(L.prim_text("float", struct.pack("<f", 0.5)), "0.5", "float")
check(L.prim_text("long", struct.pack("<q", -5)), "-5", "long")
check(L.prim_text("string", b"\0" * 8), None, "strings are not primitives")

# ref object header, current layout: count word, then the type descriptor
tdesc = h.alloc(struct.pack("<QQQQ", 0, 0, h.cstr("Node"), 32))
obj = h.alloc(struct.pack("<QQ", 2 | (3 << 32), tdesc) + b"\0" * 16)
oi = L.obj_header(h, obj)
check((oi.strong, oi.weak, oi.name), (2, 3, "Node"), "object header")
check(L.split_count((1 << 63) | (1 << 31) | 7 | (9 << 32)), (7, 9), "flag bits are masked off")

# enums
check(L.variant_name("Shape", "Shape_Rect"), "Rect", "variant name")
check(L.tag_enum_name("Shape_Tag"), "Shape", "tag type")
check(L.tag_enum_name("Tag"), None, "not a tag")
check(L.display_enum("geo__Kind"), "Kind", "namespaced enum")

print("layout tests passed" if not failures else "%d layout tests failed" % failures)
sys.exit(1 if failures else 0)
