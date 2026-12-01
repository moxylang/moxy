"""GDB pretty-printers for Moxy values.

    (gdb) source /path/to/tools/debug/moxygdb.py

or put that line in ~/.gdbinit.  Strings, lists, maps, Result values and Moxy enums
print the way `print` would show them, optionals as Some(v) or None, and ref objects
show their reference counts and fields (null when there is none).  Layouts come from
layout.py.

Not exercised against a real gdb yet: the layout code is shared with moxylldb.py (which is
tested), but the gdb glue below was written against the documented Python API only.
"""
import os
import sys

import gdb
import gdb.printing

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import layout as L  # noqa: E402

MAX_ITEMS = 1000


class Mem:
    def read(self, addr, size):
        try:
            return bytes(gdb.selected_inferior().read_memory(addr, size))
        except gdb.MemoryError as e:
            raise MemoryError(str(e))


MEM = Mem()

_BASIC = {
    "bool": "_Bool", "char": "char", "schar": "signed char", "uchar": "unsigned char",
    "short": "short", "ushort": "unsigned short", "int": "int", "uint": "unsigned int",
    "long": "long", "ulong": "unsigned long", "llong": "long long", "ullong": "unsigned long long",
    "float": "float", "double": "double", "ldouble": "long double",
}


def tname(t):
    """The name a type goes by: its typedef name, else its struct tag."""
    return t.name or t.strip_typedefs().tag or ""


def lookup(name):
    try:
        return gdb.lookup_type(name)
    except gdb.error:
        return None


def elem_type(tname_, addr):
    """gdb.Type for a slot holding a `tname_` value, when debug info has one."""
    if tname_ in _BASIC:
        return lookup(_BASIC[tname_])
    if tname_ == "string":
        return lookup("mxy_str") or lookup("char").pointer()
    if tname_ == "list":
        t = lookup("mxy_list")
        return t.pointer() if t else None
    if tname_ == "map":
        t = lookup("mxy_map")
        return t.pointer() if t else None
    if tname_ == "ref":
        ptr = L.u64(MEM, addr)
        info = L.obj_header(MEM, ptr) if ptr else None
        t = lookup(info.name) if info and info.name else None
        return t.pointer() if t else None
    if tname_ in ("pointer", "fn", "future"):
        return lookup("void").pointer()
    if tname_ == "Result":
        return None
    inner = L.opt_inner_name(tname_)
    if inner is not None:
        return lookup(L.opt_c_name(inner))
    return lookup(tname_) or lookup(tname_.replace("::", "__"))


def slot(tname_, addr, size):
    t = elem_type(tname_, addr)
    if t is None:
        t = lookup("unsigned char").array(max(size, 1) - 1)
    return gdb.Value(addr).cast(t.pointer()).dereference()


def address_of(val):
    return int(val.cast(gdb.lookup_type("unsigned long")))


class StrPrinter:
    def __init__(self, val):
        self.val = val

    def to_string(self):
        try:
            s = L.read_string(MEM, address_of(self.val))
        except (MemoryError, ValueError, gdb.error) as e:
            return "<%s>" % e
        return "null" if s is None else L.quote(s)


class ListPrinter:
    def __init__(self, val):
        self.val = val

    def info(self):
        return L.read_list(MEM, address_of(self.val))

    def to_string(self):
        try:
            return "len=%d" % self.info().len
        except (MemoryError, ValueError) as e:
            return "<%s>" % e

    def display_hint(self):
        return "array"

    def children(self):
        try:
            info = self.info()
        except (MemoryError, ValueError):
            return
        for i in range(min(info.len, MAX_ITEMS)):
            yield "[%d]" % i, slot(info.elem_name, info.at(i), info.elem_size)


class MapPrinter:
    def __init__(self, val):
        self.val = val

    def info(self):
        return L.read_map(MEM, address_of(self.val))

    def to_string(self):
        try:
            return "len=%d" % self.info().len
        except (MemoryError, ValueError) as e:
            return "<%s>" % e

    def display_hint(self):
        return "map"

    def children(self):
        try:
            info = self.info()
            pairs = info.live(MEM)[:MAX_ITEMS]
        except (MemoryError, ValueError):
            return
        for i, (k, v) in enumerate(pairs):
            yield "k%d" % i, slot(info.kname, k, info.ksize)
            yield "v%d" % i, slot(info.vname, v, info.vsize)


class ResultPrinter:
    def __init__(self, val):
        self.val = val

    def to_string(self):
        v = self.val
        names = [f.name for f in v.type.strip_typedefs().fields()]
        if int(v["ok"]):
            return "Ok(%s)" % v["val"] if "val" in names else "Ok()"
        return "Err(%s)" % v["err"] if "err" in names else "Err()"


class OptPrinter:
    """struct mxy_opt_T {bool some; T val}: Some(v) or None."""

    def __init__(self, val):
        self.val = val

    def to_string(self):
        if not int(self.val["some"]):
            return "None"
        return "Some(%s)" % self.val["val"]


def payload_field(val, variant):
    """The member of the enum's anonymous union that holds `variant`'s fields, or None."""
    for f in val.type.strip_typedefs().fields():
        if f.name == variant:
            return val[f]
        if f.name is None:
            inner = val[f]
            for g in inner.type.strip_typedefs().fields():
                if g.name == variant:
                    return inner[g]
    return None


class EnumPrinter:
    def __init__(self, val, enum_name):
        self.val = val
        self.enum_name = enum_name

    def to_string(self):
        tag = str(self.val["tag"])
        if not tag.startswith(self.enum_name + "_"):
            return "%s::<tag %s>" % (L.display_enum(self.enum_name), tag)
        variant = L.variant_name(self.enum_name, tag)
        head = "%s::%s" % (L.display_enum(self.enum_name), variant)
        payload = payload_field(self.val, variant)
        if payload is None:
            return head
        fields = payload.type.strip_typedefs().fields()
        if not fields:
            return head
        return "%s(%s)" % (head, ", ".join(str(payload[f]) for f in fields))


class RefPrinter:
    def __init__(self, val):
        self.val = val

    def to_string(self):
        addr = address_of(self.val)
        if not addr:
            return "null"
        obj = self.val.dereference()
        name = tname(self.val.type.strip_typedefs().target())
        try:
            hdr = obj[L.OBJ_HEADER_FIELD]
            strong, weak = L.split_count(int(hdr["count"]))
        except gdb.error:
            info = L.obj_header(MEM, addr)
            strong, weak = info.strong, info.weak
        return "%s(strong=%d, weak=%d)" % (name, strong, weak)

    def children(self):
        if address_of(self.val) == 0:
            return
        obj = self.val.dereference()
        for f in obj.type.strip_typedefs().fields():
            if f.name and f.name != L.OBJ_HEADER_FIELD:
                yield f.name, obj[f]


def lookup_printer(val):
    t = val.type
    if t.name == "mxy_str":
        return StrPrinter(val)
    st = t.strip_typedefs()
    if st.code == gdb.TYPE_CODE_PTR:
        target = st.target()
        if tname(target) == "mxy_list":
            return ListPrinter(val)
        if tname(target) == "mxy_map":
            return MapPrinter(val)
        fields = target.strip_typedefs().fields() if target.strip_typedefs().code == gdb.TYPE_CODE_STRUCT else []
        if fields and fields[0].name == L.OBJ_HEADER_FIELD:
            return RefPrinter(val)
        return None
    if st.code == gdb.TYPE_CODE_STRUCT:
        if tname(t).startswith("mxy_res_"):
            return ResultPrinter(val)
        if tname(t).startswith(L.OPT_C_PREFIX):
            return OptPrinter(val)
        fields = st.fields()
        if fields and fields[0].name == "tag":
            enum_name = L.tag_enum_name(tname(fields[0].type))
            if enum_name:
                return EnumPrinter(val, enum_name)
    return None


gdb.pretty_printers.append(lookup_printer)
print("moxy: GDB pretty-printers loaded")
