# Debugger formatters

LLDB and GDB scripts that show Moxy runtime values readably. Programs built with `moxy build` carry debug info (`-g -O0`) and `#line` directives, so you step through `.mxy` source; these scripts make the values readable too.

| Value | Shown as |
|---|---|
| `string` | `"hello"` (length-aware, so embedded NULs and long strings work) |
| `T[]` | `len=3 [1, 2, 3]`, expandable; elements of any type, nested lists, maps, enums |
| `map[K, V]` | `len=2 {"a": 1, "b": 2}`, expandable; removed entries are skipped, order is insertion order |
| `Result<T>` | `Ok(4)`, `Err("odd")`, `Ok()` |
| `T?` | `Some(4)`, `None`, also as list elements and map values. A `ref struct` optional is the pointer itself: `null` inside fields, lists and `Some(...)`; LLDB prints a top-level null pointer as its own `NULL` and doesn't let a formatter change that |
| enums | `Shape::Rect(3, 4)`, `Shape::Dot` |
| `ref struct` | `Person(strong=2, weak=2) {name: "ann", buddy: null, kids: len=1 [Person@0x...]}`; nested objects print as `Name@address` so cycles are safe |

## LLDB

```
(lldb) command script import /path/to/tools/debug/moxylldb.py
```

or put that line in `~/.lldbinit`. Everything is registered in a `moxy` type category, so `type category disable moxy` turns it off.

## GDB

```
(gdb) source /path/to/tools/debug/moxygdb.py
```

or put it in `~/.gdbinit`. **The GDB script has not been run against a real gdb**: gdb isn't installed on the machine it was written on. It shares `layout.py` with the LLDB script, which is tested, but the gdb glue was written from the Python API documentation. Treat it as a starting point and expect small fixes.

## How it works

- `layout.py` is the only file that knows runtime memory layouts (`runtime/str.h`, `list.h`, `map.h`, `core.h` for the value witness, `obj.h`). It reads memory through a two-line interface and imports no debugger. Lists and maps hold untyped slots, so the element type comes from the value witness each one carries (`vw->name`: `int`, `string`, `Shape`, ...).
- `moxylldb.py` and `moxygdb.py` register the formatters and use debug info (DWARF) for anything typed: enums are found by their shape (a struct whose first member is `tag` of type `<Name>_Tag`), `Result` by the `mxy_res_` prefix, optionals by the `mxy_opt_` prefix, and ref objects by a first member named `__hdr`. A list or map of `T?` names its element `T?` in the witness; the value sits at the end of the slot, after the `some` flag.

### If the object header changes

`ref struct` objects start with an `mxy_obj` header (`runtime/obj.h`). Reference counts are read from the DWARF members `__hdr.strong` and `__hdr.weak` first, so a header that keeps those names needs no change. The type name used for list elements comes from the raw layout: update `OBJ_LAYOUT` in `layout.py` (`size`, `strong`, `weak`, `name` offsets, and `count_size` if the counts get narrower). `test/layouttest.py` shows an alternative layout.

## Tests

```sh
python3 test/layouttest.py      # layout.py against hand-built structures; no debugger
moxy test/run.mxys              # builds test/sample.mxy, stops in stop() under lldb, compares with test/lldb.expected
moxy test/run.mxys --update     # rewrite the expected output
```

`run.mxys` needs lldb and permission to debug processes (an ordinary developer shell). Addresses are normalised in the comparison.
