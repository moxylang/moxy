"""LLDB formatters for Moxy values.

    (lldb) command script import /path/to/tools/debug/moxylldb.py

or put that line in ~/.lldbinit.  Strings, lists, maps, Result values and Moxy enums
print the way `print` would show them, optionals as Some(v) or None, and ref objects
show their reference counts and fields (null when there is none).  Layouts come from
layout.py.
"""
import os
import sys

import lldb

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import layout as L  # noqa: E402

MAX_ITEMS = 32     # elements shown in a summary before "..."
MAX_DEPTH = 4


class Mem:
    def __init__(self, process):
        self.process = process

    def read(self, addr, size):
        err = lldb.SBError()
        data = self.process.ReadMemory(addr, size, err)
        if err.Fail():
            raise MemoryError("cannot read %d bytes at 0x%x" % (size, addr))
        return bytes(data)


def mem_of(valobj):
    process = valobj.GetProcess()
    if not process or not process.IsValid():
        raise MemoryError("no process")
    return Mem(process)


# ---- generic value text ------------------------------------------------------

def text_of(v, depth=0):
    """Text for any SBValue: its summary when a formatter gave one, else its value or fields."""
    if depth > MAX_DEPTH:
        return "..."
    s = v.GetSummary()
    if s is not None:
        return s
    if v.GetNumChildren() == 0:
        val = v.GetValue()
        return val if val is not None else "?"
    parts = []
    for i in range(v.GetNumChildren()):
        c = v.GetChildAtIndex(i)
        name = c.GetName()
        body = text_of(c, depth + 1)
        parts.append("%s = %s" % (name, body) if name else body)
    return "{" + ", ".join(parts) + "}"


# ---- raw element formatting (lists and maps hold untyped slots) ---------------

class Ctx:
    def __init__(self, valobj):
        self.valobj = valobj
        self.mem = mem_of(valobj)
        self.target = valobj.GetTarget()


_BASIC = {
    "bool": lldb.eBasicTypeBool, "char": lldb.eBasicTypeChar, "schar": lldb.eBasicTypeSignedChar,
    "uchar": lldb.eBasicTypeUnsignedChar, "short": lldb.eBasicTypeShort, "ushort": lldb.eBasicTypeUnsignedShort,
    "int": lldb.eBasicTypeInt, "uint": lldb.eBasicTypeUnsignedInt, "long": lldb.eBasicTypeLong,
    "ulong": lldb.eBasicTypeUnsignedLong, "llong": lldb.eBasicTypeLongLong,
    "ullong": lldb.eBasicTypeUnsignedLongLong, "float": lldb.eBasicTypeFloat, "double": lldb.eBasicTypeDouble,
    "ldouble": lldb.eBasicTypeLongDouble,
}


def find_type(target, name):
    for candidate in (name, name.replace("::", "__")):
        t = target.FindFirstType(candidate)
        if t and t.IsValid():
            return t
    return None


def ref_type(ctx, ptr):
    """The `Name *` type of the ref object at ptr, from its header's type name."""
    info = obj_info_raw(ctx.mem, ptr)
    t = find_type(ctx.target, info.name) if info.name else None
    return (t.GetPointerType() if t else None), info


def elem_type(ctx, tname, addr):
    """SBType of a slot holding a `tname` value, when debug info has one."""
    if tname in _BASIC:
        return ctx.target.GetBasicType(_BASIC[tname])
    if tname == "string":
        return find_type(ctx.target, "mxy_str") or ctx.target.GetBasicType(lldb.eBasicTypeChar).GetPointerType()
    if tname == "list":
        t = find_type(ctx.target, "mxy_list")
        return t.GetPointerType() if t else None
    if tname == "map":
        t = find_type(ctx.target, "mxy_map")
        return t.GetPointerType() if t else None
    if tname == "ref":
        ptr = L.u64(ctx.mem, addr)
        return ref_type(ctx, ptr)[0] if ptr else None
    if tname in ("pointer", "fn", "future"):
        return ctx.target.GetBasicType(lldb.eBasicTypeVoid).GetPointerType()
    if tname == "Result":
        return None
    inner = L.opt_inner_name(tname)
    if inner is not None:
        return find_type(ctx.target, L.opt_c_name(inner))
    return find_type(ctx.target, tname)


def size_of(ctx, tname):
    n = L.prim_size(tname)
    if n is not None:
        return n
    t = find_type(ctx.target, tname)
    return t.GetByteSize() if t else None


def slot_value(ctx, name, addr, size, tname):
    """An SBValue for the slot at addr, typed from its witness name (raw bytes if unknown)."""
    t = elem_type(ctx, tname, addr)
    if t is None or not t.IsValid():
        t = ctx.target.GetBasicType(lldb.eBasicTypeUnsignedChar).GetArrayType(max(size, 1))
    # from the bytes rather than the address: CreateValueFromAddress sometimes hands back an invalid
    # value for synthetic children
    #
    # SBData.SetData does not copy: the buffer must outlive the value, and a temporary bytes object
    # does not (the tag of an enum in a map read back as garbage).  SetDataWithOwnership copies.
    err = lldb.SBError()
    data = lldb.SBData()
    data.SetDataWithOwnership(err, ctx.mem.read(addr, size), ctx.target.GetByteOrder(), ctx.target.GetAddressByteSize())
    return ctx.valobj.CreateValueFromData(name, data, t)


def elem_text(ctx, tname, addr, size, depth):
    if depth > MAX_DEPTH:
        return "..."
    raw = L.prim_text(tname, ctx.mem.read(addr, size))
    if raw is not None:
        return raw
    if tname == "string":
        s = L.read_string(ctx.mem, L.u64(ctx.mem, addr))
        return "null" if s is None else L.quote(s)
    if tname == "list":
        return list_text(ctx, L.u64(ctx.mem, addr), depth + 1)
    if tname == "map":
        return map_text(ctx, L.u64(ctx.mem, addr), depth + 1)
    if tname == "Result":
        return "Ok" if ctx.mem.read(addr, 1)[0] else "Err"
    if tname == "ref":
        ptr = L.u64(ctx.mem, addr)
        if not ptr:
            return "null"
        return "%s@0x%x" % (L.obj_header(ctx.mem, ptr).name or "object", ptr)
    inner = L.opt_inner_name(tname)
    inner_size = size_of(ctx, inner) if inner is not None else None
    if inner_size:
        at = L.opt_value(ctx.mem, addr, size, inner_size)
        return "None" if at is None else "Some(%s)" % elem_text(ctx, inner, at, inner_size, depth)
    v = slot_value(ctx, "elem", addr, size, tname)
    return text_of(v, depth + 1)


def list_text(ctx, addr, depth=0):
    info = L.read_list(ctx.mem, addr)
    items = [elem_text(ctx, info.elem_name, info.at(i), info.elem_size, depth)
             for i in range(min(info.len, MAX_ITEMS))]
    if info.len > MAX_ITEMS:
        items.append("...")
    return "[" + ", ".join(items) + "]"


def map_text(ctx, addr, depth=0):
    info = L.read_map(ctx.mem, addr)
    pairs = info.live(ctx.mem)
    items = []
    for k, v in pairs[:MAX_ITEMS]:
        items.append("%s: %s" % (elem_text(ctx, info.kname, k, info.ksize, depth),
                                 elem_text(ctx, info.vname, v, info.vsize, depth)))
    if len(pairs) > MAX_ITEMS:
        items.append("...")
    return "{" + ", ".join(items) + "}"


# ---- summaries ----------------------------------------------------------------

def guard(fn):
    def run(valobj, _dict):
        try:
            return fn(valobj)
        except (MemoryError, ValueError) as e:
            return "<%s>" % e
    run.__name__ = fn.__name__
    return run


@guard
def str_summary(valobj):
    addr = valobj.GetValueAsUnsigned(0)
    s = L.read_string(mem_of(valobj), addr)
    return "null" if s is None else L.quote(s)


@guard
def list_summary(valobj):
    addr = valobj.GetValueAsUnsigned(0)
    ctx = Ctx(valobj)
    info = L.read_list(ctx.mem, addr)
    return "len=%d %s" % (info.len, list_text(ctx, addr))


@guard
def map_summary(valobj):
    addr = valobj.GetValueAsUnsigned(0)
    ctx = Ctx(valobj)
    info = L.read_map(ctx.mem, addr)
    return "len=%d %s" % (info.len, map_text(ctx, addr))


def type_name(valobj):
    return valobj.GetType().GetName() or ""


def child(valobj, name):
    c = valobj.GetChildMemberWithName(name)
    return c if c and c.IsValid() else None


def result_summary_of(valobj):
    ok = child(valobj, "ok")
    if ok is None:
        return None
    if ok.GetValueAsUnsigned(0):
        val = child(valobj, "val")
        return "Ok(%s)" % text_of(val) if val is not None else "Ok()"
    err = child(valobj, "err")
    return "Err(%s)" % text_of(err) if err is not None else "Err"


def result_summary(valobj, _dict):
    return result_summary_of(valobj)


def opt_summary_of(valobj):
    """`Some(4)` or `None` for a struct mxy_opt_T {bool some; T val}."""
    some = child(valobj, "some")
    if some is None:
        return None
    if not some.GetValueAsUnsigned(0):
        return "None"
    val = child(valobj, "val")
    if val is not None and is_ref_pointer(val):
        return "Some(%s)" % ref_summary_of(val, 1)
    return "Some(%s)" % text_of(val) if val is not None else "Some()"


def opt_summary(valobj, _dict):
    try:
        return opt_summary_of(valobj)
    except (MemoryError, ValueError) as e:
        return "<%s>" % e


def enum_summary_of(valobj):
    """`Shape::Rect(3, 4)` for a Moxy enum: a struct whose first member is `tag` of type `<Name>_Tag`."""
    t = valobj.GetType()
    if t.GetTypeClass() not in (lldb.eTypeClassStruct, lldb.eTypeClassTypedef):
        return None
    tag = child(valobj, "tag")
    if tag is None:
        return None
    enum_name = L.tag_enum_name(tag.GetType().GetName() or "")
    if enum_name is None:
        return None
    enumerator = tag.GetValue()
    if enumerator is None or not enumerator.startswith(enum_name + "_"):
        return "%s::<tag %s>" % (L.display_enum(enum_name), tag.GetValueAsUnsigned(0))
    variant = L.variant_name(enum_name, enumerator)
    head = "%s::%s" % (L.display_enum(enum_name), variant)
    payload = child(valobj, variant)
    if payload is None or payload.GetNumChildren() == 0:
        return head
    return "%s(%s)" % (head, ", ".join(text_of(payload.GetChildAtIndex(i)) for i in range(payload.GetNumChildren())))


def obj_info_raw(mem, ptr):
    return L.obj_header(mem, ptr)


def ref_info(valobj):
    """(strong, weak) of a ref object pointer: DWARF members of __hdr first, the raw layout otherwise."""
    obj = valobj.Dereference()
    hdr = child(obj, L.OBJ_HEADER_FIELD) if obj and obj.IsValid() else None
    if hdr is not None:
        count = child(hdr, "count")
        if count is not None:
            return L.split_count(count.GetValueAsUnsigned(0))
    info = L.obj_header(mem_of(valobj), valobj.GetValueAsUnsigned(0))
    return info.strong, info.weak


def is_ref_pointer(valobj):
    t = valobj.GetType()
    if not t.IsPointerType():
        return False
    pointee = t.GetPointeeType()
    if pointee.GetNumberOfFields() == 0:
        return False
    return pointee.GetFieldAtIndex(0).GetName() == L.OBJ_HEADER_FIELD


def ref_summary_of(valobj, depth=0):
    addr = valobj.GetValueAsUnsigned(0)
    if not addr:
        return "null"
    name = valobj.GetType().GetPointeeType().GetName() or "object"
    obj = valobj.Dereference()
    if depth > 0:
        return "%s@0x%x" % (name, addr)
    strong, weak = ref_info(valobj)
    fields = []
    for i in range(obj.GetNumChildren()):
        c = obj.GetChildAtIndex(i)
        if c.GetName() == L.OBJ_HEADER_FIELD:
            continue
        fields.append("%s: %s" % (c.GetName(), ref_field_text(c)))
    return "%s(strong=%d, weak=%d) {%s}" % (name, strong, weak, ", ".join(fields))


def ref_field_text(c):
    if is_ref_pointer(c):
        return ref_summary_of(c, 1)
    return text_of(c, 1)


def enum_summary(valobj, _dict):
    try:
        return enum_summary_of(valobj)
    except (MemoryError, ValueError) as e:
        return "<%s>" % e


def ref_summary(valobj, _dict):
    try:
        return ref_summary_of(valobj)
    except (MemoryError, ValueError) as e:
        return "<%s>" % e


# Moxy enums and ref objects have no fixed type name, so they are found by shape.
# LLDB asks these functions about every type it is about to print.

def first_field(t):
    t = t.GetCanonicalType()
    if t.GetNumberOfFields() == 0:
        return None
    return t.GetFieldAtIndex(0)


def is_enum_type(t):
    f = first_field(t)
    if f is None or f.GetName() != "tag":
        return False
    return L.tag_enum_name(f.GetType().GetName() or "") is not None


def is_ref_type(t):
    t = t.GetCanonicalType()
    if not t.IsPointerType():
        return False
    f = first_field(t.GetPointeeType())
    return f is not None and f.GetName() == L.OBJ_HEADER_FIELD


def recognize_enum(sbtype, _dict):
    return is_enum_type(sbtype)


def recognize_ref(sbtype, _dict):
    return is_ref_type(sbtype)


# ---- synthetic children (expand lists and maps in a tree view) -----------------

class ListChildren:
    def __init__(self, valobj, _dict):
        self.valobj = valobj

    def update(self):
        self.items = []
        try:
            self.ctx = Ctx(self.valobj)
            self.info = L.read_list(self.ctx.mem, self.valobj.GetValueAsUnsigned(0))
        except (MemoryError, ValueError):
            self.info = None
        return True

    def num_children(self):
        return min(self.info.len, 1000) if self.info else 0

    def has_children(self):
        return bool(self.info and self.info.len)

    def get_child_index(self, name):
        try:
            return int(name.strip("[]"))
        except ValueError:
            return -1

    def get_child_at_index(self, i):
        if not self.info or i < 0 or i >= self.info.len:
            return None
        return slot_value(self.ctx, "[%d]" % i, self.info.at(i), self.info.elem_size, self.info.elem_name)


class MapChildren:
    def __init__(self, valobj, _dict):
        self.valobj = valobj

    def update(self):
        self.pairs = []
        try:
            self.ctx = Ctx(self.valobj)
            self.info = L.read_map(self.ctx.mem, self.valobj.GetValueAsUnsigned(0))
            self.pairs = self.info.live(self.ctx.mem)[:1000]
        except (MemoryError, ValueError):
            self.info = None
        return True

    def num_children(self):
        return len(self.pairs) * 2

    def has_children(self):
        return bool(self.pairs)

    def get_child_index(self, name):
        return -1

    def get_child_at_index(self, i):
        if not self.info or i < 0 or i >= len(self.pairs) * 2:
            return None
        k, v = self.pairs[i // 2]
        if i % 2 == 0:
            return slot_value(self.ctx, "key[%d]" % (i // 2), k, self.info.ksize, self.info.kname)
        return slot_value(self.ctx, "value[%d]" % (i // 2), v, self.info.vsize, self.info.vname)


# ---- registration -------------------------------------------------------------

def __lldb_init_module(debugger, _dict):
    mod = __name__
    cat = "moxy"
    run = debugger.HandleCommand
    run("type category define %s" % cat)
    run('type summary add -w %s -F %s.str_summary "mxy_str"' % (cat, mod))
    run('type summary add -w %s -F %s.list_summary "mxy_list *"' % (cat, mod))
    run('type summary add -w %s -F %s.map_summary "mxy_map *"' % (cat, mod))
    run('type synthetic add -w %s -l %s.ListChildren "mxy_list *"' % (cat, mod))
    run('type synthetic add -w %s -l %s.MapChildren "mxy_map *"' % (cat, mod))
    run('type summary add -w %s -x -F %s.result_summary "^mxy_res_"' % (cat, mod))
    run('type summary add -w %s -x -F %s.opt_summary "^%s"' % (cat, mod, L.OPT_C_PREFIX))
    run('type summary add -w %s --recognizer-function -F %s.enum_summary "%s.recognize_enum"' % (cat, mod, mod))
    run('type summary add -w %s --recognizer-function -F %s.ref_summary "%s.recognize_ref"' % (cat, mod, mod))
    run("type category enable %s" % cat)
    print("moxy: LLDB formatters loaded")
