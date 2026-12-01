"""Memory layouts of the Moxy runtime (runtime/*.h), kept in one place.

Both debugger front ends (moxylldb.py, moxygdb.py) read runtime values through the
functions here, so a runtime layout change is a change to this file only.  Nothing in
here imports a debugger: memory comes in through a small `Mem` interface

    mem.read(addr, size) -> bytes        (raises on unreadable memory)

All offsets are for 64-bit targets (LP64), which is what Moxy builds today.

    mxy_str     const char * pointing at the characters; a mxy_strhdr {rc, len} sits right before them
    mxy_list *  {rc, views, len, cap, vw, data}          NULL is the empty list
    mxy_map *   {rc, len, count, cap, kvw, vvw, koff, voff, esize, entries, index, icap}
    mxy_vw      value witness: size, five function pointers, name (the element type's Moxy name)
    ref object  a pointer to a struct whose first member is `__hdr` (an mxy_obj)
    T?          a ref struct, closure or pointer T: the pointer, NULL for null;
                any other T: struct mxy_opt_<T> {bool some; T val}
"""
import struct

PTR = 8

# ---- strings: runtime/str.h -------------------------------------------------

STR_LEN_OFF = -8          # int64 len, just before the characters
STR_RC_OFF = -16          # int64 rc (negative for literals)
STR_MAX = 4096            # longest string shown in full

# ---- value witness: runtime/core.h ------------------------------------------

VW_SIZE_OFF = 0
VW_NAME_OFF = 7 * PTR
VW_TOTAL = 8 * PTR

# ---- lists: runtime/list.h --------------------------------------------------

LIST_RC, LIST_VIEWS, LIST_LEN, LIST_CAP, LIST_VW, LIST_DATA = 0, 8, 16, 24, 32, 40
LIST_TOTAL = 48

# ---- maps: runtime/map.h ----------------------------------------------------

MAP_RC, MAP_LEN, MAP_COUNT, MAP_CAP = 0, 8, 16, 24
MAP_KVW, MAP_VVW, MAP_KOFF, MAP_VOFF, MAP_ESIZE, MAP_ENTRIES = 32, 40, 48, 56, 64, 72
MAP_TOTAL = 96
ENTRY_LIVE = 8            # int64 live flag inside each entry; the key and value sit at koff / voff

# ---- ref objects: runtime/obj.h ---------------------------------------------
#
# The object header is the part of the runtime that changes most often.  Everything
# that depends on it is in `obj_header` below.
#
# Header (16 bytes): a uint64 count word, then a pointer to the type's static descriptor.
#   count bits 0-30 strong, bit 31 shared, bits 32-62 weak, bit 63 immortal
#   mxy_type: drop, fmt, name (const char *), size, track

OBJ_HEADER_FIELD = "__hdr"
OBJ_LAYOUT = {
    "size": 16,
    "count": 0,
    "type": 8,
    "type_name": 16,      # offset of `name` inside mxy_type
}


class ObjHeader:
    def __init__(self, strong, weak, name):
        self.strong = strong
        self.weak = weak
        self.name = name

    def __repr__(self):
        return "ObjHeader(strong=%r, weak=%r, name=%r)" % (self.strong, self.weak, self.name)


def split_count(count):
    """(strong, weak) from a packed count word."""
    return count & 0x7FFFFFFF, (count >> 32) & 0x7FFFFFFF


def obj_header(mem, addr, layout=None):
    """Reference counts and type name of the ref object at addr, from the raw header."""
    lay = layout or OBJ_LAYOUT
    raw = mem.read(addr, lay["size"])
    strong, weak = split_count(struct.unpack_from("<Q", raw, lay["count"])[0])
    tptr = struct.unpack_from("<Q", raw, lay["type"])[0]
    name = None
    if tptr:
        name_ptr = struct.unpack_from("<Q", mem.read(tptr + lay["type_name"], 8))[0]
        name = read_cstr(mem, name_ptr) if name_ptr else None
    return ObjHeader(strong, weak, name)


# ---- readers ----------------------------------------------------------------

def u64(mem, addr):
    return struct.unpack("<Q", mem.read(addr, 8))[0]


def i64(mem, addr):
    return struct.unpack("<q", mem.read(addr, 8))[0]


def read_cstr(mem, addr, limit=256):
    out = bytearray()
    while len(out) < limit:
        chunk = mem.read(addr + len(out), 1)
        if chunk == b"\0":
            break
        out += chunk
    return out.decode("utf-8", "replace")


def read_string(mem, addr):
    """The text of the mxy_str whose characters start at addr, or None for NULL."""
    if not addr:
        return None
    n = i64(mem, addr + STR_LEN_OFF)
    if n < 0 or n > (1 << 30):
        raise ValueError("corrupt string length %d" % n)
    shown = min(n, STR_MAX)
    text = mem.read(addr, shown).decode("utf-8", "replace") if shown else ""
    return text + ("..." if n > shown else "")


def quote(text, q='"'):
    """Quote text the way the runtime does (mxy_fmt_quoted)."""
    out = [q]
    for c in text:
        if c == "\n":
            out.append("\\n")
        elif c == "\t":
            out.append("\\t")
        elif c == "\r":
            out.append("\\r")
        elif c == "\\":
            out.append("\\\\")
        elif c == q:
            out.append("\\" + c)
        else:
            out.append(c)
    out.append(q)
    return "".join(out)


class ListInfo:
    def __init__(self, addr, length, cap, vw, data, elem_size, elem_name):
        self.addr, self.len, self.cap, self.vw, self.data = addr, length, cap, vw, data
        self.elem_size, self.elem_name = elem_size, elem_name

    def at(self, i):
        return self.data + i * self.elem_size


def read_vw(mem, vw):
    """(element size, element type name) of a value witness."""
    if not vw:
        return 0, "?"
    raw = mem.read(vw, VW_TOTAL)
    size = struct.unpack_from("<Q", raw, VW_SIZE_OFF)[0]
    name_ptr = struct.unpack_from("<Q", raw, VW_NAME_OFF)[0]
    return size, read_cstr(mem, name_ptr) if name_ptr else "?"


def read_list(mem, addr):
    if not addr:
        return ListInfo(0, 0, 0, 0, 0, 0, "?")
    raw = mem.read(addr, LIST_TOTAL)
    length, cap = struct.unpack_from("<qq", raw, LIST_LEN)
    vw, data = struct.unpack_from("<QQ", raw, LIST_VW)
    if length < 0 or length > (1 << 28) or cap < length:
        raise ValueError("corrupt list header")
    size, name = read_vw(mem, vw)
    return ListInfo(addr, length, cap, vw, data, size, name)


class MapInfo:
    def __init__(self, addr, length, count, esize, koff, voff, entries, ksize, kname, vsize, vname):
        self.addr, self.len, self.count, self.esize = addr, length, count, esize
        self.koff, self.voff, self.entries = koff, voff, entries
        self.ksize, self.kname, self.vsize, self.vname = ksize, kname, vsize, vname

    def live(self, mem):
        """(key address, value address) of each live entry, in insertion order."""
        pairs = []
        for i in range(self.count):
            e = self.entries + i * self.esize
            if i64(mem, e + ENTRY_LIVE):
                pairs.append((e + self.koff, e + self.voff))
        return pairs


def read_map(mem, addr):
    if not addr:
        return MapInfo(0, 0, 0, 0, 0, 0, 0, 0, "?", 0, "?")
    raw = mem.read(addr, MAP_TOTAL)
    length, count, cap = struct.unpack_from("<qqq", raw, MAP_LEN)
    kvw, vvw, koff, voff, esize, entries = struct.unpack_from("<QQQQQQ", raw, MAP_KVW)
    if length < 0 or length > (1 << 28) or count < length or count > (1 << 28):
        raise ValueError("corrupt map header")
    ks, kn = read_vw(mem, kvw)
    vs, vn = read_vw(mem, vvw)
    return MapInfo(addr, length, count, esize, koff, voff, entries, ks, kn, vs, vn)


# ---- primitives --------------------------------------------------------------

# value witness name -> (struct format, how to print)
_PRIMS = {
    "bool": ("<?", "bool"),
    "char": ("<c", "char"),
    "schar": ("<b", "int"),
    "uchar": ("<B", "int"),
    "short": ("<h", "int"),
    "ushort": ("<H", "int"),
    "int": ("<i", "int"),
    "uint": ("<I", "int"),
    "long": ("<q", "int"),
    "ulong": ("<Q", "int"),
    "llong": ("<q", "int"),
    "ullong": ("<Q", "int"),
    "float": ("<f", "float"),
    "double": ("<d", "double"),
    "pointer": ("<Q", "ptr"),
}


def float_text(v, single=False):
    """Shortest round-tripping text, as mxy_fmt_double / mxy_fmt_float print it."""
    if v != v:
        return "nan"
    if v in (float("inf"), float("-inf")):
        return "inf" if v > 0 else "-inf"
    text = ""
    for prec in range(1, 10 if single else 18):
        text = "%.*g" % (prec, v)
        back = struct.unpack("<f", struct.pack("<f", float(text)))[0] if single else float(text)
        if back == v:
            break
    if not any(c in text for c in ".eni"):
        text += ".0"
    return text


def prim_text(name, data, nested=True):
    """Text for a value of primitive witness `name` stored in `data`, or None if name is not one."""
    spec = _PRIMS.get(name)
    if spec is None:
        return None
    fmt, kind = spec
    if len(data) < struct.calcsize(fmt):
        return None
    v = struct.unpack_from(fmt, data)[0]
    if kind == "bool":
        return "true" if v else "false"
    if kind == "char":
        text = v.decode("latin-1")
        return quote(text, "'") if nested else text
    if kind == "float":
        return float_text(v, single=True)
    if kind == "double":
        return float_text(v)
    if kind == "ptr":
        return "0x%x" % v if v else "null"
    return str(v)


# ---- optionals: struct mxy_opt_<T> { bool some; T val; } -----------------------
#
# Lists and maps of T? name the element `T?` in their witness.  `val` is the last
# member and C sizes are multiples of their alignment, so it sits at size - sizeof(T).

OPT_C_PREFIX = "mxy_opt_"


def opt_inner_name(name):
    """The witness name of T for an element named `T?`, or None when name is not an optional."""
    if not name.endswith("?") or len(name) < 2:
        return None
    inner = name[:-1]
    if inner.endswith("[]"):
        return "list"
    if inner.startswith("map["):
        return "map"
    return inner


def opt_c_name(inner):
    """The C struct of an optional whose T has witness name inner: mxy_opt_int, mxy_opt_str, mxy_opt_geo__Kind."""
    return OPT_C_PREFIX + ("str" if inner == "string" else inner.replace("::", "__"))


def prim_size(name):
    """Byte size of a primitive or handle witness name, or None for anything else."""
    spec = _PRIMS.get(name)
    if spec is not None:
        return struct.calcsize(spec[0])
    if name in ("string", "list", "map", "ref", "fn", "future", "chan"):
        return PTR
    return None


def opt_value(mem, addr, size, inner_size):
    """Address of the value inside the optional at addr (size bytes), or None when it is null."""
    if not mem.read(addr, 1)[0]:
        return None
    return addr + size - inner_size


# ---- Moxy enums --------------------------------------------------------------

def variant_name(enum_type, enumerator):
    """`Rect` from the tag enumerator `Shape_Rect` of enum `Shape`."""
    prefix = enum_type + "_"
    return enumerator[len(prefix):] if enumerator.startswith(prefix) else enumerator


def tag_enum_name(tag_type):
    """`Shape` from the tag's type name `Shape_Tag`, or None when it is not a Moxy enum tag."""
    return tag_type[:-4] if tag_type.endswith("_Tag") and len(tag_type) > 4 else None


def display_enum(enum_type):
    """`Shape` from the C name `geo__Shape`: print shows the enum without its namespace."""
    return enum_type.split("__")[-1]
