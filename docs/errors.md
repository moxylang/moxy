# Diagnostics

Moxy checks your program before any C is generated, and reports problems like this:

```
error: match is not exhaustive; missing Color::Blue
  --> src/main.mxy:4:5
   |
 4 |     match c {
   |     ^^^^^
  = help: add the missing arms or a '_ =>' arm
```

- **error** stops compilation with exit code 1. A syntax error stops at the first one; type errors are all reported, followed by a count.
- **warning** is printed and compilation continues.
- **note** points at a related location, such as the first definition of a duplicate.
- **help** lines suggest a fix.

The path is relative to the current directory, and errors inside included files name that file and its line. Colors are used when stderr is a terminal (set `NO_COLOR` to disable them).

**Errors from the C compiler.** Names Moxy doesn't know are assumed to come from C headers. When one of them is wrong (a misspelled C function, a wrong argument to a C API), the C compiler reports it. The generated code carries `#line` directives, so those messages also point at your `.mxy` file and line.

**Runtime errors.** Bounds and key checks happen at run time and stop the program with a *panic* (exit code 101). A failed `assert` exits with code 1. See [Runtime panics](#runtime-panics).

In the messages below, `<name>`, `<type>` and `<n>` stand for the actual values. Types are written in Moxy syntax: `int[]`, `map[string, int]`, `Result<int>`, `Result<int, ParseError>`, `Node?`, `fn(int) -> int`.

## Lexing and includes

| Message | Cause |
|---|---|
| `unterminated string literal` | a string has no closing `"` on its line; strings can't span lines (use `"a\n"` or adjacent literals) |
| `unterminated character literal` | a `'` without its closing `'` |
| `unterminated block comment` | `/*` without `*/` |
| `unexpected character '<c>'` | a byte that isn't part of the language, often a stray Unicode character |
| `unterminated '\(' in string interpolation` | `"\(x"` is missing the closing `)` |
| `unexpected <token> in interpolation` | `"\(a b)"`: the interpolated part must be one expression |
| `cannot find '<file>'` | `#include "x.mxy"` wasn't found next to the including file, in an include directory or dependency, or in the standard library; a file never resolves to itself |
| `cannot read '<file>'` | the file exists but couldn't be read |

## Syntax

| Message | Cause |
|---|---|
| `expected <thing>, found <token>` | the general parse error; the most common case is `expected ';'`, which points just after the previous token and suggests adding `;` |
| `unclosed '{' — reached end of file` | a block was never closed |
| `unexpected '<token>' in expression` | an expression was expected, for example `int x = ;` |
| `unexpected end of file in expression` | the file ended mid-expression |
| `expected a declaration` | something at file level that isn't a declaration, function or directive |
| `expected a name in declaration, found '<token>'` | e.g. `int = 5;`, or a reserved word used as a name: `char *string;` |
| `expected a name or '{' after 'struct'` | `struct` with neither a tag nor a body |
| `expected a type`, `expected a parameter type`, `expected a field declaration` | a type was required here |
| `functions cannot be defined inside other functions` | nested function definitions; use a lambda |
| `lambda parameters need names` | `(int) => ...` should be `(int x) => ...` |
| `expected a function call after '\|>'` | the right side of a pipe must be a call, a name or a member |
| `expected 'in' in for-in loop` | `for x of xs` or a missing `in` |
| `'string' is a type; did you mean string(value)?` | `string` used where a value is expected |
| `unclosed match` | a `match` block was never closed |
| `unclosed select` | a `select` block was never closed |
| `a select arm is c.recv(), v = c.recv(), c.send(value), timeout(ms) or default` | a `select` arm that isn't a channel operation, such as `print(x) => ...` |
| `only a receive binds a value: v = c.recv()` | `v = c.send(1) => ...` |
| `expected '(' after the channel type: chan<T>(capacity) or chan<T>()` | `chan<int> c = chan<int>;` |
| `#else without #if`, `#elif without #if`, `#endif without #if`, `unterminated #if block` | unbalanced conditional directives |
| `'..=' needs an end: a[i..=j]` | `xs[1..=]` |

Unsupported C extensions such as `__attribute__((...))` on a declaration also show up as syntax errors; see [C syntax Moxy doesn't parse](book/reference.md#c-syntax-moxy-doesnt-parse) for workarounds.

A `;` can be left off an expression statement when the next token starts a new line. Declarations always need their `;`:

```c
int x = 5          // error: expected ';'
print(x)           // fine
```

## Declarations and types

| Message | Cause |
|---|---|
| `'<name>' is already declared` | two different things share a name in the same namespace |
| `function '<name>' is defined twice` (+ note) | two bodies for one function; definitions in different `#if` branches are allowed |
| `global '<name>' is defined twice` | two initialized definitions of one global |
| `function '<name>': names starting with mxy_ are reserved`, `global '<name>': names starting with mxy_ are reserved` | the runtime owns the `mxy_` prefix, so a program can't define or declare a function or global with it (also when the name is a namespace); `extern` declarations of runtime functions and globals are fine |
| `redefinition of struct '<name>'` | two bodies for one struct outside of different `#if` branches |
| `struct '<name>' cannot contain itself` | a struct field of its own type by value; use a pointer or a `ref struct` |
| `typedef '<name>' refers to itself` | a cyclic typedef |
| `unknown type '<ns::name>'` | a namespaced type that doesn't exist; plain unknown names are treated as C types |
| `unknown namespace '<name>'` | `using x;` where `x` isn't a namespace |
| `array size must be a constant expression` | `int a[n];` with a runtime `n`; use a list |
| `variables cannot have type void`, `cannot store a void value` | |
| `'auto' declarations need an initializer` | `auto x;` |
| `cannot infer a type from null`, `cannot infer a type for '<name>'` | `auto x = null;` |
| `'weak' is only allowed on struct fields` (also `'unowned'`, `'strong'`, `'atomic'`) | |
| `weak fields must hold a ref struct` (also `unowned`, `strong`) | `weak Point p;` where `Point` is a value struct; `weak Node? p;` is fine |
| `void can't be optional`, `a C array can't be optional; use a list (T[]) instead` | `void?`, `int buf[4]?` |
| `a Result's error type can't be void` | `Result<int, void>` |
| `unowned fields are only allowed in ref structs` | `unowned` in a plain `struct` |
| `unions cannot hold managed values like strings, lists or maps` | use a Moxy `enum` with payloads instead |
| `ref unions are not supported` | |
| `static locals of managed types need a literal or null initializer` | `static string s = make();` |
| `a channel carries values; chan<void> has none` | |
| `a channel's capacity is an integer, found <type>` | `chan<int>("big")` |
| `main must return void or int` | |
| `main takes no parameters, (string[] args), or (int argc, char **argv)` | |

## Expressions

| Message | Cause |
|---|---|
| `<context>: expected <type>, found <type>` | a value of the wrong type in an initializer, assignment, argument, return or element; `<context>` says which |
| `<context>: cannot use a C value of unknown type as <type>` | the result of an undeclared C function can't become a list, map or other managed value; declare the function with an `extern` prototype so Moxy knows its type |
| `cannot add a number to a string` | `"n=" + 5`; use `"n=\(5)"` or `string(5)` |
| `'<op>' between string and <type>` | another operator mixing strings and other types |
| `'<op>' is not defined for strings` | e.g. `s * 2`; use `s.repeat(2)` |
| `'<op>' is not defined between <type> and <type>` | e.g. adding a list to an int, or `==` on structs |
| `only '+=' works on strings` | `s -= "x"` |
| `strings are immutable; build a new string instead` | `s[0] = 'x'` |
| `the left side of an assignment must be a variable, field or element` | |
| `'<name>' is read-only` | assigning to a property such as `xs.len` |
| `cannot assign to a slice; assign to its elements, as in s[i] = x` | `xs[1..3] = ys` |
| `'<op>' needs a variable` | `5++` |
| `'-' needs a number, found <type>`, `'~' needs an integer` | |
| `cannot dereference a value of type <type>` | `*x` on a non-pointer |
| `cannot index a value of type <type>`, `index must be an integer` | |
| `cannot cast <type> to <type>` | casts between managed types, or from a managed type to a plain one |
| `cannot cast to string; use string(value) to format a value` | `(string)42` |
| `the branches of '?:' have different types: <type> and <type>` | |
| `a void value cannot be used as a condition`, `a list cannot be used as a condition` (also `a map`, `a slice`; + help: use `.is_empty()`), `a Result cannot be used as a condition`, `a struct value cannot be used as a condition`, `an optional <type> cannot be used as a condition` (+ help: compare it with null) | `if (x)` works on an optional `ref struct`, closure or pointer, not on an `int?` |
| `cannot infer the element type of an empty list` | `auto xs = [];`; write `int[] xs = [];` |
| `cannot infer the type of this initializer` | a `{...}` where no type is known |
| `map literals need 'key: value' entries` | `map[string, int] m = {1, 2};` |
| `too many values for <struct>`, `too many values in initializer for <type>` | |
| `unexpected initializer for a struct / an array / a list` | e.g. `"k": v` entries in a struct initializer |
| `'{}' cannot initialize <type>` | `Result<int> r = {};` |
| `<Type> has no field '<name>'` | |
| `'->' needs a pointer; use '.' on struct values`, `'.' on a pointer; use '->'` | `ref struct` values accept either |
| `'<name>' is a type, not a value` (+ help: construct it with `Name{ ... }`) | |
| `'<name>' is a namespace, not a value` | |
| `unknown name 'A::B'`, `unknown function 'A::B'` | a path that resolves to nothing |
| `cannot interpolate a void value`, `cannot print a void value`, `cannot convert a void value to a string` | |
| `ranges are only valid in for-in loops` | `int[] r = 0..5;`; inside brackets a range is a slice, `xs[0..5]` |
| `cannot slice a value of type <type>` (+ help) | `n[1..]` on something that isn't a list, string, slice or C array, including a C value whose type Moxy can't see |
| `cannot slice a pointer (<type>): its length is unknown` (+ help) | `p[0..n]` on a `T *`; slice the C array, or copy into a list |
| `slice bounds must be integers` | `xs["a"..2]` |
| `the length of this array is unknown, so its slice needs an end` (+ help: `a[i..n]`) | `ext[2..]` on `extern int ext[];` |
| `an array of unknown length cannot be a slice` | passing such an array where a `T[..]` is expected; slice it with an end |

### Optionals

| Message | Cause |
|---|---|
| `<context>: expected <T>, found <T>?, which may be null` (+ help: check it with `if (x != null)`, or use `?.`, `??` or `!`) | a `T?` used where a `T` is needed, outside any check that narrows it |
| `<T>? may be null; it has no '<name>'` | `x.name` or `x.m()` on an optional; check it, or write `x?.name` or `x!.name`. For a `weak` field the help suggests `!`, `?.` or a local copy |
| `'<op>' is not defined on <T>?`, `cannot index a value of type <T>?`, `<name> is not callable (type <T>?)` | arithmetic, `[i]` or a call on an optional |
| `'!' needs an optional value; this is <type>, which is never null` | `x!` on a value type that isn't optional |
| `'??' needs an optional on its left; <type> is never null` | |
| `'?.' needs an optional on its left; <type> is never null` (+ help: use `.`) | |
| `cannot cast <T>? to <U>` | casts don't unwrap optionals with a tag; use `!` or a check |
| `<context>: expected <T>?, found <U>?` | optionals of unrelated types; number optionals (`i32?` to `long?`) convert |
| `patterns for an optional are Some(value), None and _`, `Some binds one value`, `None binds nothing` | |
| `match is not exhaustive; missing None` / `Some(_)` / `Some(_), None` | |
| warning `'<name>' may be null, but <Type> is not optional` (+ note where null comes from, + help `make it optional: <Type>? <name>`) | a non-optional `ref struct` declaration that can hold null: `Node n = null;`, `Node n;`, a literal that leaves a `Node` field out, `return null;` from a function returning `Node`, `null` for a `Node` parameter, or a `Node?` stored in a `Node`. A warning in 0.4, an error from 0.5. The language server offers the fix |
| warning `a value that may be null is used as a non-optional <Type>` | the same, where Moxy can't point at a declaration |

Narrowing ends at an assignment, so `if (n != null) { n = find(); print(n.name); }` reports `may be null` at `n.name`; a loop that assigns the variable checks its body as if the variable had just been assigned.

**Warning** `'<name>' is not declared in Moxy code; assuming it comes from C` (+ help: `did you mean '<other>'?`) appears when an unknown name is one or two edits away from a Moxy name, at the first place the name is used. If it really is a C name you can ignore it; otherwise it's almost always a typo.

## Calls and methods

| Message | Cause |
|---|---|
| `<function> takes <n> argument(s), got <n>` | |
| `<method>() takes <n> argument(s), got <n>` | builtin methods on strings, lists, maps and Results |
| `<Type> has no method '<name>'`, `<Type> has no field or method '<name>'` | |
| `'<name>' is a method; call it as <name>()` | `xs.push` without parentheses (`.len` is the exception: it's a property) |
| `<method>() needs elements that implement Eq; <type> does not`, `sort() needs elements that implement Ord; <type> does not` (+ help) | `contains`, `index_of` or `sort` on a slice whose element type lacks the interface |
| `cannot call <method>() on a temporary value` (+ help: store it in a variable first) | `make().push(1)`: mutating methods need a variable, field or element |
| `<name> is not callable (type <type>)`, `field '<name>' is not a function` | |
| `construct <T> with <T>{ ... } instead of calling it`, `'<T>' is a type, not a function` | `Point(1, 2)` |
| `cannot sort a list of <type>` | `sort()` needs an element type that implements `Ord`: numbers, strings, or a type with `impl Ord` |
| `map needs a function that returns a value`, `filter needs a function that returns bool`, `<method> expects a function like (x) => ...`, `<method> expects a function taking <type>` | |
| `await needs a Future, found <type>` | |
| `chan<T> has no method '<name>'` (+ help: channels have `send(value)`, `recv()` and `close()`) | |
| `sent value: expected <type>, found <type>` | `c.send("text")` on a `chan<int>` |
| `cancelled() takes no arguments` | |
| warning `this Future is dropped at once, which cancels the call` (+ help) | a `Future` function, or an `async` function or lambda, called as a statement; dropping the handle cancels the call (an async call runs until it first waits, and is cancelled there). Keep the handle and `await` it, or call a plain function |
| `Future<T> has no method '<name>'` (+ help: a Future has `timeout(ms)`) | a method on a `Future` other than `timeout`; await it for its value |
| `timeout() takes 1 argument, got <n>`, `timeout takes milliseconds as an integer, found <type>` | `f.timeout(ms)` |
| `'async' marks a function: async T name(...) { ... }`, `'async' marks a function, not a parameter`, `'async' marks a function, not a field` | `async` before a variable, typedef, parameter or field |
| `'<method>' returns a Future, so its receiver must be a ref struct` (+ help) | an `async` (or `Future`) method in an `impl` of a value type: its `self` points at the caller's variable, which may be gone before the call finishes. Use a `ref struct`, or a `static` method that takes the value |
| `assert takes a condition and an optional message`, `panic takes one message`, `string(...) takes one value` | |
| `'<T>' is not a struct defined in Moxy` | `T{...}` literals need a Moxy struct |

### Methods and interfaces

| Message | Cause |
|---|---|
| `<type> does not implement <Iface>` (+ note: required by the bound `T: <Iface>` on `<generic>`) | a generic's argument doesn't meet a bound; the help suggests the impl or the bound to add |
| `<T> has no method '<name>'` (+ help: add a bound that declares it) | a method on a type parameter that none of its bounds declares |
| `'<op>' is not defined between <T> and <T>` (+ help: add `Eq`, `Ord` or `Num` to the bounds) | `==` needs `Eq`, `<` needs `Ord`, `+ - * / %` need `Num` on a type parameter; with `Num`, the other operand must be a `T` or an integer literal |
| `Num is built in: only the integer and floating-point types implement it` | `impl Num for Point` |
| `dyn Num has no methods to call; Num only allows arithmetic in generic code` | |
| `impl <Iface> for <type> is missing method '<name>'` | a required method isn't in the impl |
| `method '<name>' doesn't match interface <Iface>: expected <sig>, found <sig>` | |
| `'<name>' is not a method of interface <Iface>` | an impl of an interface has an extra method |
| `method '<name>' is defined twice`, `<type> already has a method '<name>'` | one name per type across all its impls |
| `<type> already implements <Iface>` | two impls of the same interface (and arguments) |
| `<type> already implements <Iface>; built-in types can't replace it` | standard interfaces are for Moxy structs and enums |
| `Drop is only for ref struct: value types are copied, so drop() would run once per copy; use a ref struct for resources that must be released once` | `impl Drop for` a struct, an enum or a built-in type |
| `'self' is implicit in methods; remove this parameter`, `a static method has no self`, `cannot assign to 'self'` | |
| `'<name>' is a static method; call it as <T>::<name>()`, `'<name>' takes self; call it on a value, as in x.<name>()` | |
| `drop() runs by itself when the last reference goes; it can't be called` | |
| `every type parameter of this impl must appear in its target` | `impl<T, U> Box<T>` |
| `methods can't have their own type parameters yet` | |
| `interface methods can't be static`, `interface <I> declares '<name>' twice`, `'<name>' is a standard interface; pick another name` | |
| `unknown interface '<name>'`, `'<name>' is a type, not an interface` | in a bound, an impl or a `static if (T: Iface)` condition |
| `<x>.<m>() is ambiguous: <type> has <n> methods of that name` | `Into<string>` and `Into<int>` both apply; give the result a type |
| `interface <I> can't be used with dyn: method '<m>' takes Self` (or returns Self), `dyn <I>: generic interfaces can't be used with dyn yet` | |
| `a dyn <I> always holds a value; it can't be null` | |

### Enums and Result

| Message | Cause |
|---|---|
| `<Enum> has no variant '<name>'` | |
| `<Enum>::<V> takes <n> value(s), got <n>` | constructor arity |
| `<Enum>::<V> carries <n> value(s); pass them in parentheses` | `Shape::Circle` without its payload |
| `Ok(...) needs a Result<T> context` (+ help) | `auto r = Ok(5);`; give `r` a type or return it from a `Result` function |
| `Ok(...) needs a value`, `Ok() of Result<void> takes no value`, `Err(...) needs a message`, `Err(...) needs an error value` | |
| `Err value: expected <E>, found <type>` | an `Err` of the wrong type for `Result<T, E>` |
| `'?' on a Result needs the function to return a Result; <f>() returns <type>` (+ help) | `?` returns early, so the function must return a `Result` |
| `'?' on an optional needs the function to return an optional; <f>() returns <type>` (+ help: give a fallback with `??`) | |
| `'?' can't convert the error type <E> to <F>, which <f>() returns (<type>)` (+ help: `impl Into<F> for E { F into() { ... } }`) | the errors differ, `E` doesn't implement `Into<F>`, and `F` isn't `string` (or `E` can't be formatted) |
| `'?' needs a Result or an optional; this is <type>` | |
| `'?' can't return from inside defer`, `'?' returns from a function; it can only be used inside one` | |
| `'?' in a lambda needs its return type known` (+ help) | a lambda whose return type is inferred |
| `this function must return a value` | `return;` in a non-void function |
| `a void function cannot return a value` | |

## Compile-time reflection

| Message | Cause |
|---|---|
| `static for runs over T.fields, T.variants or a variant's .fields` | `static for x in xs` with a run-time list; use a plain `for` |
| `<type> is an enum; walk <type>.variants instead`, `<type> is a struct; walk <type>.fields instead`, `<type> has no fields; .fields needs a struct or ref struct` | `.fields` or `.variants` on the wrong kind of type; ask `T.is_struct` or `T.is_enum` first |
| `<type> has no .elem`, `<type> has no .key`, `<type> has no .value` (+ help) | `T.elem` on something that is not a list, slice or optional, or `T.key`, `T.value` on a non-map |
| `a type has no compile-time property '<name>'` (+ help listing the ones that exist) | `Point.size` |
| `'<name>' is not the variable of an enclosing static for` | `v.[f]` or `f.type` with another name |
| `'.<name>' is a type, not a value`, `'.<name>' is a compile-time list, not a value` | using `T.elem` or `T.fields` where a value goes |

## select

| Message | Cause |
|---|---|
| `a select receive needs a channel, found <type>`, `a select send needs a channel, found <type>` | `n.recv() => ...` where `n` isn't a channel |
| `timeout takes milliseconds as an integer, found <type>` | |
| `select has more than one default arm`, `select has more than one timeout arm` | |
| `select has both a default and a timeout arm` (+ help) | `default` runs at once when nothing is ready, so the timeout could never fire |
| `select needs at least one arm` | `select {}` |

## match

| Message | Cause |
|---|---|
| `match is not exhaustive; missing <Enum>::<V>, ...` (+ help) | add the missing arms or `_ =>`. Nested gaps are spelled out: `missing Some(Err(_))`, `missing Shape::Rect(_, _)` |
| `match is not exhaustive; missing Err(_)` / `Ok(_)` / `false` | |
| `match on strings needs a '_ =>' arm`, `match on this value needs a '_ =>' arm`, `match on <Struct> needs a '_ =>' arm` | numbers, chars, strings and struct fields holding them can't be exhausted |
| help `a guarded arm never counts as covering its pattern` | the match would be exhaustive if the guards always held; add an unguarded arm |
| `cannot match on a value of type <type>` | e.g. lists, maps or unions |
| `pattern '<path>' does not belong to <Enum>` | `Color::Red` used to match a `Shape` |
| `<Enum> has no variant '<name>'` | an unknown variant, or a capitalized name that is neither a variant nor a constant |
| `<Enum>::<V> carries <n> value(s), the pattern binds <n>` | too many values in the pattern |
| `patterns for a Result are Ok(value), Err(error) and _` | |
| `Ok binds one value`, `Err binds one error` | |
| `pattern of type <type> cannot match <type>`, `this pattern does not fit a value of type <type>` | a literal of the wrong type, or a literal where a variant is expected |
| `pattern '<name>' does not fit a value of type <type>` | `Some(x)` or `Circle(r)` against a value that has no such constructor |
| `'<name>' is bound twice in this pattern` | `Rect(w, w)`; compare with a guard: `Rect(w, h) if w == h` |
| `'<name>' would bind a void value` | `Ok(v)` on a `Result<void>` |
| `'<name>' is not bound by the first alternative`, `this alternative does not bind '<name>'` (+ help) | every alternative of `p1 \| p2` binds the same names |
| `'<name>' is <type> here but <type> in the first alternative` | the same name bound at different types |
| `a struct pattern cannot match a value of type <type>` | `Point{ ... }` against something that isn't a struct |
| `pattern '<Name>' cannot match a value of type <type>` | `Size{ ... }` against a `Point` |
| `<Struct> has no field '<name>'`, `field '<name>' is named twice in this pattern` | |
| `a pattern cannot read the weak field '<name>'` / `atomic field` | read it into a local first |
| `'<name>' is a field of an anonymous member; a pattern cannot name it` | |
| `a pattern cannot read the fields of a shared ref struct` (+ help) | read them inside `lock` |
| `unreachable match arm: the arms above already match every value it does` (+ help) | an arm after `_`, a repeated variant, or a case an earlier unguarded arm covers. The first two used to be warnings |
| `this alternative never matches: earlier patterns cover it` | `1 \| 2 => ..., 3 \| 2 => ...` |

## Control flow

| Message | Cause |
|---|---|
| `break outside of a loop or switch`, `continue outside of a loop` | |
| `return is not allowed inside defer`, `break is not allowed inside defer`, `continue is not allowed inside defer` | deferred code runs during cleanup and can't jump |
| `switch needs an integer, found <type>` (+ help for strings: use `match`) | |
| `cannot iterate over a value of type <type>` | for-in works on lists, maps, strings, C arrays, channels and ranges |
| `a channel loop has one variable` | `for i, v in c` on a channel |
| `cannot iterate over an array of unknown length` | |
| `range bounds must be integers`, `a range loop has one variable` | |
| `function declarations inside functions are not supported` | |

## Memory and ownership rules

These protect the automatic memory management (see [memory.md](book/memory.md)):

| Message | Cause and fix |
|---|---|
| `cannot modify '<name>' inside a lambda; captured values are copies` | the lambda received a copy of `<name>`, so assigning to it would change nothing outside; pass the value as a parameter, or use a `ref struct` for shared state |
| `<context>: this lambda captures '<name>' and cannot become a plain C function pointer` (+ help) | a C function pointer has nowhere to keep the captured value; declare the parameter as a closure, `fn(int) -> int` |
| `'<name>' needs its own block inside a switch` (+ help) | a `case` label can jump past the variable's initialization; write `case 1: { string s = ...; break; }` |
| `unions cannot hold managed values like strings, lists or maps` | a union can't know which member to release; use an `enum` with payloads |
| warning `'<function>' uses goto together with managed values or defer; goto skips automatic cleanup` | `goto` jumps don't release values or run `defer` |
| warning `strong reference cycle: Child.owner -> Parent.kids -> Child` (+ help `make it weak: weak Parent owner;`) | `ref struct` types that can hold each other in a loop through strong fields; make the back-pointer `weak` or `unowned`, or mark the field `strong` to keep it. The rule is in [memory.md](book/memory.md#cycles) |
| `a ref struct <T> made inside a gate can't leave it: ref structs have identity and can't be copied out` (+ help `` move the allocation out of the gate: create it before `gate {` and fill it inside ``) | a `ref struct` that may have been made inside `gate { }` is returned, or stored into a variable, global or object declared outside the gate. Values count as made outside only when read straight from something declared outside (a variable, parameter, global, or a field or element of one), or from a gate-local variable that is never changed and was initialized that way; a call's result or a literal counts as made inside. See [Gates](book/memory.md#gates) |
| `<type> holds ref structs that may be made inside the gate; they can't be copied out` (+ the same help) | the same, for a value holding `ref struct`s (a list of them, a struct with one as a field) |
| `goto can't be used inside a gate: it would jump past the gate's start or end`, `a label can't be used inside a gate: ...` | a jump into or out of a gate would skip opening or closing its arena; use `break`, `continue` or `return` |
| `a case label of a switch outside a gate can't be inside the gate` (+ help) | the switch would jump into the gate's body; put the whole switch inside the gate, or the gate inside the case |
| `a ref struct <T> made inside a gate can't be passed to async '<f>': the call may outlive the gate, and ref structs can't be copied out` | an async call made inside a gate runs on the heap and may finish after the gate closes, so its arguments are copied out, and an object can't be; make the object before `gate {` |
| `` '<f>' is `in gate`: its result is made in its caller's gate, so it can't be returned from inside a gate of its own, which would copy it out `` (+ help) | an `in gate` function returns without a copy; declare the result before the inner `gate {` and return it after the block |
| `` '<f>' can't be `in gate`: an async function's body never runs in its caller's gate `` (or `a Future function's`) | async calls and futures allocate on the heap; drop `in gate` |
| `gate (...) needs an Arena, found <type>` (+ help) | `gate (x) { }` allocates from an `Arena` of `std/arena.mxy`; make one with `Arena::new()`, or use `gate { }` |

## Threads

Values that cross into a task, out of one or through a channel must be safe to share (see [Sharing between threads](book/reference.md#sharing-between-threads)):

| Message | Cause and fix |
|---|---|
| `<type> can't be passed to future '<f>' (parameter '<p>'): it is a plain ref struct, which can't cross threads` (+ help: declare it `shared ref struct <T>`) | a `Future` function's parameter. `it holds <T>, a plain ref struct` when the type contains one (a struct field, a list element, a map value) |
| `<type> can't be returned from future '<f>': ...` | a `Future<T>` whose `T` is or holds a plain `ref struct` |
| `<type> can't be sent on a channel: ...` | `chan<T>(n)` where `T` is or holds a plain `ref struct` |
| `<type> can't be captured by a lambda passed to future '<f>' ('<name>'): ...` | a lambda written as a `Future` argument that captures a plain `ref struct` |
| `<type> can't be held by shared ref struct '<S>' (field '<f>'): ...` | a field of a `shared ref struct` that is or holds a plain `ref struct` |
| `<type> can't be passed to future '<f>' (parameter '<p>'): it is a slice, a view of storage this thread keeps using` (+ help: `.to_list()`) | a slice parameter, or a type holding one, crossing threads |
| `<type> can't be passed to future '<f>': it is an async call's Future, which stays on the thread that called it` (+ help) | an `async` call's `Future` (or a list, slice or optional of them) given to a `Future` function. Also `can't be returned from future '<f>'`, `can't be sent on a channel`, `can't be stored in shared ref struct <S>` and `can't be captured by a lambda passed to future '<f>' ('<name>')`. Await it on its own thread and pass the result, or make the receiver `async`. The compiler knows a `Future` is an async call's when it comes from one directly or from a variable initialized with one; elsewhere the runtime panics as it crosses |
| `field '<f>' of shared ref struct <S> is written outside a lock` (+ help: write the field inside `lock (x) { ... }`) | assigning a field, `++`/`--`, `&x.f` or a mutating method (`x.items.push(v)`), outside `lock` on that object. Copy an object reached through another (`a.b.c = 1`) into a local and lock that |
| `field '<f>' of shared ref struct <S> is lent by address to a method outside a lock` (+ help: call the method inside `lock (x) { ... }`) | a value method called on a struct field (`x.pos.len()`) receives the field itself |
| `field '<f>' of shared ref struct <S> is read outside a lock` (+ help: read it inside `lock (x) { ... }`) | reading a field that holds a counted value (string, list, map, closure, object, a value holding one, or a type parameter) outside `lock` on the variable it is reached through; another thread could replace it and free the value being read. A lambda's body is outside the lock it is written in. Scalars and `atomic` fields need no lock |
| `atomic fields are only allowed in shared ref structs` | `atomic` in a plain `struct` or `ref struct` |
| `atomic fields hold an integer, bool or C pointer, found <type>` | `atomic string s;`, `atomic double d;`; guard those with `lock` instead |
| `an atomic field can't have a bit width` | `atomic int flags : 3;` |
| `'<op>' on atomic field '<f>' is not one atomic operation` | `*=`, `/=`, `%=`, `<<=`, `>>=` on an atomic integer, or anything but `=` on an atomic `bool` or pointer; loop on `__atomic_compare_exchange_n(&x.f, ...)` |
| `lock needs a shared ref struct, found <type>` | `lock` on a plain `ref struct` or anything else |
| `lock needs a variable` | `lock (make()) { ... }`; store the object in a local first |
| `lock needs an object, found an optional; check it for null first` | `lock (x)` where `x` is a `T?` that isn't narrowed |
| `'<x>' can't be assigned inside lock (<x>) { ... }` | the block would unlock a different object than it locked |

### Actors

| Message | Cause and fix |
|---|---|
| `field '<f>' of actor <A> is reached only by its own methods` (+ help: add a method that returns it) | reading or writing an actor's field anywhere but in its own methods: from outside, through another actor of the same type, or inside a lambda in one of its methods (which may run elsewhere, later). Add a method and await it |
| `<type> can't be passed to actor message '<m>' (parameter '<p>'): it is a plain ref struct, which can't cross threads` | a message's argument is or holds a plain `ref struct` (or a slice, or an async call's `Future`). Calls on `self` inside the actor's own methods aren't messages and may pass anything |
| `<type> can't be returned from actor message '<m>': ...` | a method called from outside returns a plain `ref struct` (or a type holding one) |
| `<type> can't be handed to actor <A> (field '<f>'): ...` (+ help: make the field optional, leave it out here, and set it in a method) | an actor literal giving a field a value that can't cross threads |
| `a method of actor <A> can't be async: called from outside, it is a message already` | drop `async`; callers get a `Future<T>` already |
| `a method of actor <A> can't return a Future: called from outside, it returns one already` | return the value itself |
| `actor <A> can't implement <I>: its methods would be called directly, from any thread` | an `impl Iface for A`; only `Drop` is allowed |
| `<A>::<m> is a message of actor <A>; it can't be used as a function` | taking a method as a function value; wrap it in a lambda that sends it |
| `a pattern cannot read the fields of actor <A>` | a struct pattern on an actor |
| `lock needs a shared ref struct, found <A>` (+ help: an actor needs no lock) | `lock (a)` on an actor |

### Parallel loops and spawn

| Message | Cause and fix |
|---|---|
| `<type> can't be captured by a parallel for ('<name>'): ...`, `... by a spawn block ('<name>')`, `... by a lambda passed to future 'par_map' ('<name>')` | the body reads a plain `ref struct` (or a slice, or an async call's `Future`) from outside |
| `<type> can't be read by par_map on another thread: ...`, `<type> can't be returned by par_map's function on another thread: ...` | `par_map` over, or producing, a list whose elements can't cross threads |
| `<type> can't be returned from a spawn block: ...` | the block returns a plain `ref struct` |
| `cannot modify '<x>' inside a parallel for; its body runs on several threads at once` (+ help) | assigning a variable from outside, a global, or a list other than by the loop variable (`out[j] = ...`); write results into a list by index (`out[i] = ...`) or use `par_map` |
| `'<x>' is written by index in this parallel for, so its body can't otherwise use it` | the body both writes `out[i]` and reads `out` (another iteration may be writing it) |
| `cannot modify '<x>' inside a spawn block; it runs on another thread, with a copy` | return the value instead and await it |
| `return can't leave a parallel for: its iterations run at once, on several threads`, `break can't stop a parallel for: ...` | use `continue` to end an iteration |
| `parallel for runs over a range of integers: parallel for i in 0..n { ... }` | `parallel for x in xs`; loop over the indices, or use `par_map` |
| `par_map needs a function that returns a value` | |

## Lint warnings

`moxy lint` (and the matching `moxyfmt.yaml` settings) adds:

| Warning | Setting |
|---|---|
| `unused variable '<name>'` (names starting with `_` are exempt) | `lint: unused_vars` |
| `'<name>' shadows a variable declared at line <n>` | `lint: shadow_vars` |
| `empty if body`, `empty while body`, `empty for body` | `lint: empty_blocks` |

## Runtime panics

A panic prints its message and the source location, then exits with code 101:

```
panic: index 10 out of range for list of length 3
  at src/main.mxy:5:13
```

| Message | Cause |
|---|---|
| `index <i> out of range for list of length <n>` | `xs[i]`, `insert`, `remove`, `first`, `last` |
| `slice [<a>, <b>) out of range for list of length <n>` | `xs.slice(a, b)` |
| `slice <a>..<b> out of range for <list, string, array or slice> of length <n>` (also `<a>..=<b>`, `<a>..`) | `xs[a..b]` and the other range forms, when the range leaves the value or ends before it starts |
| `index <i> out of range for slice of length <n>` | `s[i]` on a `T[..]` |
| `pop from an empty list` | |
| `key <key> not found in map` | `m[k]` or `m.get(k)` with a missing key; use `get_or` or `has` |
| `string index <i> out of range (length <n>)`, `string slice [<a>, <b>) out of range (length <n>)` | |
| `unwrap of Err: <message>` | `r.unwrap()` on an error; a typed error is formatted as `print` would |
| `unwrapped a null <type>?` | `x!` when `x` is null, including a `weak` field whose object is gone |
| `call of a null closure` | calling an unset `fn(...)` variable |
| `read through a dead unowned reference` | reading an `unowned` field after its object was freed (debug builds only) |
| `call through an empty dyn value` | calling a method on a `dyn` variable that was never given a value |
| `await on a null future` | |
| `an async call's Future crossed into another thread (<how>); it stays on the thread that called it` | an `async` call's `Future` the compiler couldn't see (in a list declared `Future<T>[]`, a struct field, a closure) was passed to a `Future` function, returned from one, sent on a channel or stored in a `shared ref struct` |
| `await on an async call's Future on a thread other than the one that called it; ...`, `waiting on an async call's Future on a thread other than ...` | an `async` call's `Future` reached another thread through a global (globals aren't checked) and was awaited, or given to `all`, `race` or `timeout`, there |
| `await on an unfinished async call while holding a lock; ...` | inside `lock (x) { ... }` (or with a `std/sync` lock held) code can't switch away, so nothing else on the thread could finish the async call. Await it after the block |
| `race of no futures: nothing could finish first` | `race([])` |
| `a null future in all or race`, `a null future in timeout`, `timeout on a null future` | |
| `send on a null channel`, `receive from a null channel`, `close of a null channel` | a `chan<T>` variable that was declared but never given a channel |
| `channel capacity <n> is negative` | `chan<int>(-1)` |
| `select has no channel to wait on` | every channel in a `select` without `default` or `timeout` is `null`, so it would wait forever |
| `select waits only on closed channels, in arms that need a value` | every arm of a `select` without `default` or `timeout` is `v = c.recv()` on a closed, empty channel (or a `null` one), so no arm can ever fire |
| `values of type <type> cannot be sorted` | |
| ``a plain ref struct <T> crossed into another thread (<how>); declare it `shared ref struct <T>` `` | a closure or `dyn` value holding a plain `ref struct` was passed to a task, returned from one, sent on a channel or stored in a `shared ref struct` (the compiler can't see inside those) |
| `out of memory` | allocation failed |
| `out of memory for a task stack`, `cannot create a fiber for a task` | a worker couldn't get another stack to run on while a task waits (address space or, on Windows, fiber creation exhausted) |
| `cannot start the timer thread` | the first timed wait inside a task (`select` with `timeout`, a socket timeout) couldn't start the thread that keeps deadlines |
| `a ref struct <T> made inside the gate at <file:line:col> would outlive it here; it can't be copied out. Make it before the gate opens` | a function called inside a gate stored an object the gate made (or a `weak` or `unowned` reference to one) somewhere older: an object from outside, a global, a list or map held there. The compiler rejects the cases it sees in the gate's own body; this is the check on everything else. The same message names `a closure` or `a dyn value` when one of those can't be copied |
| `a value from the gate at <file:line:col> was used after the gate closed; it escaped without being copied out` | debug builds only: a pointer into a closed gate's memory was read (or stored, or freed). The compiler copies every escape it knows about, so this is a C pointer kept past the gate, or a bug in the compiler |
| `gates closed out of order` | a gate's closing found another gate still open inside it; the compiler never generates that, so something jumped out of a gate without closing it |
| `entered an arena after its free()`, `reset an arena after its free()`, `freed an arena after its free()` | an `Arena` was used after `free()` |
| `` entered an arena that a `gate (...)` block already has open `` | a second `gate (a)` block of the same arena opened while one was open (nested, in another task, or on another thread); one block of an arena at a time |
| `` reset an arena inside a `gate (...)` block of it ``, `freed an arena inside ...` | `reset()` or `free()` would give back the memory of the block that is running; call it after the block |
| `<message>` | `panic("message")` |
| `deadlock: actor <A> awaits actor <B> at <loc>, and actor <B> awaits actor <A> at <loc>` | actors whose running messages await each other (any cycle; every await is named). Caught like any panic in an actor message: the awaiting message fails |
| `deadlock: actor <A> awaits a message to itself, which can't start until this one ends; call the method on self instead` | an actor's message awaited a call to the same actor through a reference other than `self` |
| `message to a null actor` | a method call on an actor reference that is null (an unset `A?` unwrapped by C code) |
| `<message>` (+ `in actor <A>'s <m>(), awaited`, `at <loc>`) | the panic of an actor's call or a `spawn` block, raised again where its `Future` was awaited; the first `at` is where it happened |
| `<message>` (+ `in a parallel for` or `in par_map`, `at <loc>`) | a panic in a parallel loop's body, raised in its caller after the loop |

Inside an actor's message, a `spawn` block, or a chunk of a parallel loop, a panic is caught at that boundary instead of ending the program; see [Crash isolation](book/reference.md#crash-isolation). When a cast's message panics, or a call's whose `Future` nobody awaits, it is printed and the program goes on:

```
panic: unknown word 'cat'
  at src/main.mxy:44:30
  in actor WordStore's strict() sent at src/main.mxy:70:11; the actor goes on with its next message
```

A panic while holding a lock is still fatal there, and adds the line `note: this panic happened while holding a lock, so it ends the program even inside an actor message, a spawn block or a parallel loop`.

In debug builds a program whose `main` returns with `ref struct` objects still alive lists them on stderr, grouped by where they were made, and `moxy test` fails the test:

```
leak: 3 Node objects still alive, allocated at src/main.mxy:12
  = help: objects that hold each other strongly are never freed; make the back-pointer weak or unowned (MOXY_LEAKS=0 turns this report off)
```

When panics were caught (in actor messages, spawn blocks or parallel loops), the report adds `= note: <n> panics were caught ...; what their unwound frames held was never released and may be listed here`.

A failed assertion prints the condition (or your message) and exits with code 1:

```
assertion failed: assert(total == 6)
  at tests/sum.mxy:9:5
```
