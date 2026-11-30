# Moxy language reference

Moxy is C11 plus a small set of additions: managed strings, lists and maps, tagged enums with `match`, `Result` error values, closures, futures, namespaces, `defer`, and automatic memory management. Any C you write inside a `.mxy` file means what it means in C. This reference covers what Moxy adds and how it interacts with C.

- [Lexical structure](#lexical-structure)
- [Types](#types)
- [Declarations](#declarations)
- [Generics](#generics)
- [Methods and interfaces](#methods-and-interfaces)
- [Expressions](#expressions)
- [Statements](#statements)
- [Pattern matching](#pattern-matching)
- [Errors and Result](#errors-and-result)
- [Built-ins and methods](#built-ins-and-methods)
- [Closures](#closures)
- [Concurrency](#concurrency)
- [Modules](#modules)
- [Working with C](#working-with-c)
- [Standard library](#standard-library)

Memory management has its own chapter: [memory.md](memory.md).

## Lexical structure

**Comments**: `// line` and `/* block */`.

**Reserved words**: every C11 keyword, plus `bool`, `true` and `false` (keywords in C23 too). `string` and `null` are the string type and the null pointer, but they can also name a variable, parameter, field or function, as they can in C.

**Contextual words**: `match`, `in`, `defer`, `await`, `namespace`, `using`, `ref`, `weak`, `fn`, `map`, `Result`, `Future`, `Ok`, `Err`, `impl`, `interface`, `dyn`, `self` and `Self` have meaning only in their own syntax. They remain valid identifiers elsewhere, so C code that uses `map`, `in` or `match` as variable names keeps compiling.

**Literals**

| Kind | Examples |
|---|---|
| integer | `42`, `0x2A`, `0b101010`, `052`, `42u`, `42L`, `9000000000` (inferred `long`) |
| float | `3.14` (double), `2.5f` (float), `1e9`, `0x1p4` |
| char | `'a'`, `'\n'`, `'\x41'` |
| string | `"text"`, `"tab\tnewline\n"`; adjacent literals concatenate: `"a" "b"` |
| interpolated string | `"\(name) is \(age) years old"` |
| bool | `true`, `false` |
| null | `null` (also C's `NULL`) |

Inside a string, `\(expr)` evaluates `expr` and formats it the way `print` does. Interpolation nests: `"outer \("inner \(x)")"`.

## Types

### C types

All C types work as written: `int`, `unsigned long`, `char *`, `const char *`, fixed arrays `int buf[16]`, function pointers `int (*cmp)(const void *, const void *)`, `struct`, `union`, C `enum`, and `typedef`. Types from headers (`FILE`, `size_t`, `SDL_Window`) can be used without declaring them.

### `bool`

`bool` with `true` and `false`. Comparisons and logical operators produce `bool`, so `print(1 < 2)` prints `true`.

### `string`

An immutable, reference-counted UTF-8 byte string. In generated C it is a `const char *` to NUL-terminated data, so it can be passed to any C function that reads a string.

```c
string name = "moxy";
string greeting = "hello " + name;      // concatenation
bool same = greeting == "hello moxy";   // content comparison
print(name.len, name.upper(), name[0]); // 4 MOXY m
```

- `==`, `!=`, `<`, `<=`, `>`, `>=` compare contents; comparing with `null` compares the pointer.
- `s[i]` is a bounds-checked `char`.
- A `char *` from C becomes a `string` by copying, which happens automatically on assignment, or explicitly with `string(p)`.
- Adding a number to a string is an error. Use interpolation: `"n = \(n)"`.

### Lists: `T[]`

Growable, bounds-checked arrays with value semantics (copy-on-write).

```c
int[] xs = [1, 2, 3];
xs.push(4);
int[] ys = xs;    // independent copy
ys[0] = 100;      // xs[0] is still 1
Point[] pts = [Point{ .x = 1, .y = 2 }];
int[][] grid = [[1, 2], [3, 4]];
```

`int[] xs = [];` is an empty list. `null` is also an empty list. Lists of any type work, including structs, enums, other lists, maps, strings, closures and ref objects.

### Maps: `map[K, V]`

Hash maps that remember insertion order, with value semantics. Keys can be any type with equality: numbers, chars, bools, strings, enums, or structs of those.

```c
map[string, int] ages = {"ada": 36, "grace": 45};
ages["linus"] = 21;              // insert or replace
int a = ages["ada"];             // panics if the key is missing
int z = ages.get_or("zed", 0);   // default instead of panic
if (ages.has("grace")) { ... }
```

### `Result<T>`

A success value of type `T` or an error message. See [Errors and Result](#errors-and-result).

### `Future<T>`

The handle of a function running on another thread. See [Concurrency](#concurrency).

### Closures: `fn(A, B) -> R`

A callable value that may carry captured variables. `fn(int)` with no arrow returns `void`. See [Closures](#closures).

### Structs

Moxy defines a typedef for every struct you define, so `struct Point { ... }` can be used as `Point`. A trailing `;` after the closing brace is optional when the brace ends the line.

```c
struct Point { double x; double y; }

typedef struct {
    string name;
    int[] scores;          // managed fields are fine
    map[string, string] tags;
} Player;
```

Structs are values. Assigning a struct copies it, and managed fields inside are retained, so the copy is independent.

### `ref struct`

A shared, reference-counted object.

```c
ref struct Node {
    string name;
    Node[] children;
    weak Node parent;      // does not keep the parent alive
}

Node root = Node{ .name = "root" };
Node same = root;          // same object
same.name = "renamed";     // root.name is "renamed" too
```

Use `.` to access fields (Moxy dereferences automatically). `==` compares identity. A ref variable can be `null`.

### Enums

A Moxy enum has no `=` values and no trailing `;`. Variants can carry data:

```c
enum Color { Red, Green, Blue }

enum Shape {
    Circle(double radius),
    Rect(double w, double h),
    Label(string text),
    Empty
}

Color c = Color::Red;
Shape s = Shape::Rect(2.0, 3.0);
```

An enum with an `=` value or a trailing `;` is a plain C enum, and its constants are global: `enum Mode { READ = 1, WRITE = 2 };`.

### Type inference with `auto`

`auto x = expression;` gives `x` the expression's type, as in C23: `auto names = ["a", "b"];` declares a `string[]`.

## Declarations

### Variables

C declarations, including several declarators per line and fixed arrays. A managed local without an initializer starts empty (`null`).

Global variables can have any initializer. Initializers that aren't C constants run once at startup, before `main`.

### Functions

C function syntax. Functions can be used before they're defined, so no forward declarations are needed (but they're allowed). Parameters are passed by value: a list parameter is the caller's list, and modifying it inside the function modifies a copy.

### `main`

```c
void main() { ... }                      // exits 0
int main() { return 3; }                 // exit code 3
void main(string[] args) { ... }         // args[0] is the program
int main(int argc, char **argv) { ... }  // classic C
```

### Namespaces

```c
namespace geo {
    struct Point { double x; double y; }
    double dist2(Point a, Point b) { ... }
    namespace shapes { ... }
}

geo::Point p = geo::Point{ .x = 1.0, .y = 2.0 };
using geo;                         // bring geo's names into scope
Point q = Point{ .x = 0.0, .y = 0.0 };
```

In generated C, namespaced names become `geo__Point` and `geo__dist2`.

## Generics

Structs, `ref struct`s, Moxy enums and functions can take type parameters, written in `<...>` after the name:

```c
struct Pair<A, B> { A first; B second; }
enum Option<T> { Some(T value), None }
ref struct Tree<T> { T value; Tree<T> left; Tree<T> right; }

T first<T>(T[] xs) { return xs[0]; }
Pair<B, A> swap<A, B>(Pair<A, B> p) { return Pair<B, A>{ .first = p.second, .second = p.first }; }
```

Generic declarations go at the top level or directly inside a namespace, on their own (not inside a `typedef` or a function body). Unions can't be generic.

### Type arguments

Write the arguments after the name, or leave them out where Moxy can work them out:

```c
Pair<int, string> p = Pair<int, string>{ .first = 1, .second = "a" };
auto q = Pair{ .first = 1, .second = "a" };   // from the field values
Pair<long, string> r = { 2, "b" };            // from the declared type

Option<int> none = Option::None;              // from the declared type
auto some = Option::Some("x");                // from the payload
auto other = Option<long>::None;              // written out

int x = first([1, 2, 3]);                     // from the arguments
long y = first<long>(longs);                  // written out
int z = make();                               // from the expected type, for T make<T>()
fn(int) -> int f = id<int>;                   // one instance as a function value
```

Inference looks at the arguments first, then at the type the result is assigned to, then at lambdas and other values that need a type from context (`(x) => ...`, `{...}`, `[]`, `null`, `Enum::Variant`). When two arguments give a type parameter different number types, the wider one wins (`int` and `double` give `double`); any other disagreement is an error. A type parameter nothing determines is an error that names it:

```
error: cannot infer type parameter T of make
  = help: name the type at the call, as in make<int>(...)
```

Instances are ordinary types: `Pair<int, string>[]` is a list of them, they can be fields, map values and enum payloads, they print as `Pair<int, string> { first: 1, second: "a" }`, and `match` works on generic enums the same way as on others (`Some(v) =>` or `Option::Some(v) =>`).

### Where `<` starts a type-argument list

`<` after a name opens type arguments only when the program declares that name as a generic struct, enum or function (in any file it includes). Everywhere else it is C's less-than, so `a < b` keeps meaning what it means in C. In an expression the list must also be followed by `(`, `{` or `::` (or, after a generic function's name, by `;`, `,`, `)`, `]` or `}`), and a closing `>>` closes two lists. Writing type arguments after a name that isn't generic is an error: `'Point' is not generic; it takes no type arguments`.

### Type parameters inside a generic

A generic body is checked once, where it is written, with each type parameter standing for an unknown type. Without a bound, a type parameter's values can be copied, assigned, passed, returned, stored in lists, maps, structs and enums, printed and interpolated, and nothing else: `a + b`, `a == b`, `if (a)`, casts and field access are errors in the body, whatever the instances would be.

```c
T add<T>(T a, T b) { return a + b; }
// error: '+' is not defined between T and T
```

A bound names interfaces after a colon: `<T: Ord>`, `<K: Hash + Eq>`, `<T: Into<string>>`, `<T: geo::Sized>`. Inside the body a bounded parameter has the methods its bounds declare, `==` and `!=` with `Eq`, `<`, `<=`, `>` and `>=` with `Ord`, and `.sort()` on a `T[]` with `Ord`. Every instantiation is checked against the bounds, and an argument that doesn't implement one is an error at the use, naming the type, the interface and the bound:

```c
T bigger<T: Ord>(T a, T b) { return a > b ? a : b; }
bigger(1, 2);       // fine: int implements Ord
bigger(p, p);       // error: P does not implement Ord
                    // note: required by the bound T: Ord on bigger
                    // help: implement it: impl Ord for P { ... }
```

Bounds on generic structs and enums (`struct Sorted<T: Ord>`) are checked the same way when an instance is named. See [Methods and interfaces](#methods-and-interfaces) for which types implement which interfaces.

A name in a generic declaration that looks like a type parameter (`U`, `K2`) but isn't declared is an error, `unknown type parameter 'U'`, instead of being taken for a C type.

### What it compiles to

Each distinct set of type arguments gets its own C struct, enum or function, named after the generic and its arguments: `Pair<int, string>` is `struct Pair__int__string`, `first<long>` is `first__long`, and `Option<char *>` is `Option__pchar` (pointers spell `p`, `const` spells `c`, lists `list_`, namespaces prefix as usual: `geo__Vec__double`). Instances are made once per program, however many files use them, and only for the arguments actually used. Instance functions are `static`. Generic declarations can't be repeated under different `#if` conditions yet.

## Methods and interfaces

### Methods

An `impl` block adds methods to a type. Inside a method, `self` is the receiver: for a value type it is a pointer to the caller's value (`Point *self`), read and written with `.`; for a `ref struct` it is the reference. `static` methods have no `self` and are called through the type.

```c
struct Point { double x; double y; }

impl Point {
    double len() { return sqrt(self.x * self.x + self.y * self.y); }
    void scale(double k) { self.x *= k; self.y *= k; }
    static Point at(double x, double y) { return Point{ .x = x, .y = y }; }
}

Point p = Point::at(3, 4);
p.scale(2);                 // changes p
print(p.len());             // 10.0
Point *pp = &p;
pp.scale(0.5);              // also through a pointer to the type
fn(double, double) -> Point make = Point::at;
```

- Methods work on structs, `ref struct`s, Moxy enums, generic instances, built-in types (`impl string`, `impl int[]`) and C types (`impl FILE`). Inside a method on a built-in type, `self.len()` and other built-in methods read through `self`; elsewhere write `*self`.
- A method can change a value receiver: calling it on a variable, field or list element changes that variable, field or element. Calling it on a temporary (`Point::at(1, 2).len()`) works on a copy.
- `.` on a pointer reads a field only through `self`; other pointers still use `->`.
- `Self` names the implementing type inside an `impl` or `interface` block: `static Self empty() { return Self{ .items = [] }; }`.
- A user method takes priority over a built-in method of the same name on that type.
- A type has one method of each name across all its `impl` blocks, inherent or for interfaces. Two interfaces that both declare `name()` can't both be implemented for one type.
- `self` is implicit: declaring it as a parameter is an error, as are assigning to it, using it in a static method, calling a static method on a value (`p.at(1, 2)`) and calling a method that takes `self` through the type (`Point::len()`).
- Methods can't have their own type parameters yet.

### Generic impls

`impl<T>` adds methods to every instance of a generic type that matches its target. Bounds on the impl's parameters limit which instances get the methods.

```c
struct Pair<A, B> { A first; B second; }

impl<T: Eq> Pair<T, T> {
    bool same() { return self.first == self.second; }
    Pair<T, T> swapped() { return Pair<T, T>{ .first = self.second, .second = self.first }; }
}

impl Pair<string, int> {
    string show() { return "\(self.first):\(self.second)"; }
}

Pair<int, int> p = Pair<int, int>{ 2, 5 };
print(p.same());            // false
```

Every type parameter of the impl must appear in its target. A method of a generic impl is instantiated, like a generic function, for each set of arguments it is used with. Calling a method whose impl exists but whose bounds the type doesn't meet is an error that points at that impl.

### Interfaces

An interface lists methods a type can provide. A method with a body is a default that an impl may replace; one without is required.

```c
interface Shape {
    double area();
    string name();
    string describe() { return "\(self.name()) of area \(self.area())"; }
}

impl Shape for Point {
    double area() { return 0; }
    string name() { return "point"; }
}

double total<T: Shape>(T[] xs) {
    double t = 0;
    for x in xs { t += x.area(); }
    return t;
}
```

- An impl must provide every required method with the declared signature (`Self` and the interface's type arguments filled in), and nothing that isn't in the interface.
- Interfaces can take type parameters: `interface Into<U> { U into(); }`. A type can implement the same interface once per set of arguments (`impl Into<string> for V` and `impl Into<int> for V`); a call is then chosen by the type the result is assigned to (`string s = v.into();`), or, inside a generic, by the parameter's bound.
- Interface methods can't be `static`. Interfaces live in namespaces like other names (`impl geo::Sized for Circle`).
- A bounded generic calls the concrete method directly: interfaces cost nothing at run time unless you ask for `dyn`.

### Standard interfaces

| Interface | Method | Used by |
|---|---|---|
| `Eq` | `bool eq(Self other)` | `==`, `!=`, map keys, `contains`, `index_of` |
| `Ord` | `int cmp(Self other)` (negative, zero, positive) | `<`, `<=`, `>`, `>=`, `sort()` |
| `Hash` | `uint64_t hash()` | map keys |
| `Format` | `void format(Buf *b)` | `print`, interpolation, `string(x)`, nested values |
| `Into<U>` | `U into()` | explicit conversions |
| `Drop` | `void drop()` | runs when a value is released, before its fields |

Built-in types implement `Eq`, `Hash` and `Format` (numbers, `string`, pointers, lists of `Eq` elements, `Result`s, and `Eq` for maps), and numbers, `string` and pointers implement `Ord`. Structs and enums implement `Eq`, `Hash` and `Format` structurally when every field or payload does, with no impl needed. A `ref struct` compares and hashes by identity. The standard methods can be called directly: `(3).cmp(5)`, `"a".hash()`, `p.eq(q)`.

An `impl` replaces the structural version:

```c
struct Version { int major; int minor; string tag; }

impl Eq for Version {
    bool eq(Version o) { return self.major == o.major && self.minor == o.minor; }
}
impl Hash for Version {
    uint64_t hash() { return (uint64_t)(self.major * 100 + self.minor); }
}
impl Ord for Version {
    int cmp(Version o) { return self.major != o.major ? self.major - o.major : self.minor - o.minor; }
}
impl Format for Version {
    void format(Buf *b) { b.put("v\(self.major).\(self.minor)"); }
}
```

`Buf` is the output buffer inside `format()`; `b.put(x)` appends any value as `print` would. `Eq`, `Ord`, `Hash`, `Format` and `Drop` can be implemented only for Moxy structs, `ref struct`s and enums; built-in types keep their own. `==` on a `ref struct` that implements `Eq` is true for the same object or for two objects whose `eq()` says so, and comparing with `null` compares the reference.

**Drop.** `drop()` runs when a value is released, before its managed fields are, and can't be called directly. A `ref struct` is released once, when its last reference goes. A value type (struct or enum) is released once for every copy: assigning it, storing it in a list or map, or passing it to a function that changes its parameter makes a copy, and each copy runs `drop()` when it goes. A resource that must be closed exactly once belongs in a `ref struct`. Inside `drop()`, `match *self` reads the value in place; copying `*self` into a variable makes another value that will be dropped too.

### dyn

`dyn Iface` is the only dynamic dispatch. A value becomes `dyn` where a `dyn` type is expected (a declaration, an argument, a return, a list element), and its type must implement the interface.

```c
dyn Shape s = Point{ .x = 1, .y = 2 };
dyn Shape[] all = [s, Circle{ .r = 1 }];
for x in all { print(x.describe()); }

dyn Shape erase<T: Shape>(T x) { return x; }   // a bounded parameter converts too
```

- A `dyn` value is a pair of a reference-counted box and a pointer to a static vtable (`mxy_vt_Shape`), one per interface and type. A value type is boxed as a copy; a `ref struct` is retained, so changes to the object show through.
- Copying a `dyn` shares its box. Printing one formats the value inside.
- `dyn` values have no `==` or `<`. A `dyn` local declared without a value prints as `null`, and calling a method on it panics with a location.
- An interface can be used with `dyn` only when it has no type parameters and none of its methods take or return `Self`. `dyn Drop` is an error.

### What it compiles to

A method is a plain C function named after its type: `p.len()` is `Point_len(&p)`, a method on a `ref struct` takes the reference (`Counter_bump(c)`), a namespaced type prefixes as usual (`geo__V_get`), built-in types spell as in generics (`string_shout`, `list_int_total`), and a method of a generic impl instance carries the arguments (`Pair_same__int`). An interface method's C name includes the interface's arguments when it has them (`Version_into__string`). A `dyn` call is a call through the vtable: `vt->area(data)`.

## Expressions

### Operators

Precedence, highest first:

| Level | Operators | Associativity |
|---|---|---|
| postfix | `f(x)` `a[i]` `a.b` `a->b` `x++` `x--` | left |
| unary | `-` `+` `!` `~` `*` `&` `++x` `--x` `sizeof` `_Alignof` `(T)x` `await` | right |
| multiplicative | `*` `/` `%` | left |
| additive | `+` `-` | left |
| shift | `<<` `>>` | left |
| relational | `<` `<=` `>` `>=` | left |
| equality | `==` `!=` | left |
| bitwise | `&`, then `^`, then `\|` | left |
| logical | `&&`, then `\|\|` | left |
| pipe | `\|>` | left |
| conditional | `c ? a : b` | right |
| assignment | `=` `+=` `-=` `*=` `/=` `%=` `&=` `\|=` `^=` `<<=` `>>=` | right |
| comma | `,` | left |

Moxy-specific meanings:

- `string + string` concatenates; `s += t` appends.
- `list + list` concatenates; `xs += ys` appends.
- `==` and `!=` compare lists, maps, `Result`s, enums and structs by value, through `eq()` when the type implements `Eq` (see [Standard interfaces](#standard-interfaces)). On `ref struct`s they compare identity unless the type implements `Eq`.
- `<`, `<=`, `>` and `>=` on a struct or enum call its `cmp()` when it implements `Ord`.
- `a |> f(b)` means `f(a, b)`, and `a |> f` means `f(a)`.

### Literals for composite values

```c
Point p = Point{ .x = 1, .y = 2 };        // struct literal
Point q = (Point){ 1, 2 };                // C compound literal
Point r = { .y = 5 };                     // initializer, other fields zero
int[] xs = [1, 2, 3];                     // list literal
map[string, int] m = {"a": 1, "b": 2};    // map literal
Shape s = Shape::Circle(1.5);             // enum variant
```

### Lambdas

```c
(int x) => x * 2
(string s, int n) => s.repeat(n)
() => print("hi")
(int x) => {
    int y = x + 1;
    return y * y;
}
```

The return type is inferred from the body.

## Statements

Everything in C works: blocks, `if`/`else` (with or without braces), `while`, `do`/`while`, `for (;;)`, `switch`/`case`/`default` (including GNU `case 1 ... 5:`), `break`, `continue`, `return`, `goto` and labels.

A trailing `;` after an expression statement is optional when the next token begins a new line or is `}`.

### for-in

```c
for i in 0..10 { }        // 0 through 9
for i in 1..=10 { }       // 1 through 10
for x in xs { }           // list elements
for i, x in xs { }        // index and element
for k in m { }            // map keys
for k, v in m { }         // keys and values, in insertion order
for c in "text" { }       // chars
for i, c in "text" { }
for v in fixed_array { }  // C arrays with a known length
for x in make_list() { }  // any expression
```

Range bounds are evaluated once. A collection is held for the duration of the loop, so modifying it in the body changes a copy and doesn't disturb the iteration.

### defer

`defer statement;` runs `statement` when the enclosing block ends, including through `return`, `break` and `continue`. Several defers run in reverse order.

```c
FILE *f = fopen(path, "r");
if (!f) { return Err("cannot open"); }
defer fclose(f);
```

## Pattern matching

`match` branches on enums, `Result`s, integers, chars, strings and bools:

```c
match shape {
    Shape::Circle(r) => print("circle", r),
    Shape::Rect(w, h) => {
        print("rect", w, h);
    }
    Label(text) => print(text),     // the enum name may be left off
    _ => print("something else"),
}

match code {
    0 => print("ok"),
    1 => print("warning"),
    _ => print("error"),
}
```

- A pattern binds each payload value by position. Use `_` to skip a value.
- An arm's body is a statement or a block, followed by `,` or a newline.
- Matching an enum, `Result` or `bool` must cover every case or include `_ =>`; anything else must include `_ =>`. A missing case is a compile error that names it.
- `break` and `continue` inside an arm apply to the enclosing loop.

## Errors and Result

A function that can fail returns `Result<T>`:

```c
Result<int> parse_digit(char c) {
    if (c < '0' || c > '9') { return Err("not a digit: \(c)"); }
    return Ok(c - '0');
}

Result<void> save(string path, string data) {
    if (!store(path, data)) { return Err("cannot write \(path)"); }
    return Ok();
}
```

Using the result:

```c
match parse_digit('7') {
    Ok(n) => print(n),
    Err(e) => print("error:", e),
}

int n = parse_digit('x').unwrap_or(0);
if (r.is_err()) { print(r.error()); }
int v = r.unwrap();                 // panics with the error message on Err
```

`Ok(...)` and `Err(...)` need a known `Result` type from their context: a return, an assignment, an argument, or a typed declaration.

A **panic** stops the program with a message and exit code 101. It happens on `panic("message")`, an out-of-range index, a missing map key, `unwrap()` of an `Err`, calling a null closure, or reading through a `weak` field whose object is gone. A failed **assert** exits with code 1.

A null or invalid memory access (a null `ref struct`, a bad C pointer) and a stack overflow are reported the same way, with exit code 101:

```
panic: null or invalid memory access (address 0x10)
  at main.mxy:7:5
```

The `at` line names the statement that was running. Debug builds record it as each statement starts; `--release` builds skip that bookkeeping, so they report the fault without a line.

## Built-ins and methods

### Functions

| Built-in | Meaning |
|---|---|
| `print(a, b, ...)` | prints the values separated by spaces, then a newline |
| `assert(cond)` / `assert(cond, "message")` | stops with the source location if `cond` is false |
| `panic("message")` | stops with the message |
| `string(value)` | formats any value as a string; copies a C `char *` |

`print` and interpolation format values as follows:

- integers in decimal;
- floats in the shortest form that reads back exactly (`0.1`, `3.0`, `10.0`), with an exponent from `1e16` up and below `1e-4` (`1e+20`, `1.5e-07`);
- `bool` as `true` or `false`, and `char` as the character;
- lists as `[1, 2]`, maps as `{"a": 1}`, structs as `Point { x: 1, y: 2 }`, enums as `Shape::Circle(1.5)`, and `Result`s as `Ok(1)` or `Err("...")`;
- values of unknown C types through C's `_Generic`;
- any type that implements `Format` through its `format()` method, wherever it appears (inside lists, maps, fields and payloads too).

### string

| Method | Result |
|---|---|
| `s.len` | length in bytes (`long`) |
| `s.is_empty()` | `bool` |
| `s.contains(t)`, `s.starts_with(t)`, `s.ends_with(t)` | `bool` |
| `s.find(t)` | index or `-1` |
| `s.slice(a, b)` | bytes `[a, b)` |
| `s.split(sep)`, `s.lines()` | `string[]` |
| `s.trim()`, `s.upper()`, `s.lower()` | `string` |
| `s.replace(a, b)`, `s.repeat(n)` | `string` |
| `s.chars()` | `char[]` |
| `s.at(i)`, `s[i]` | `char` |
| `s.to_int()` | `Result<long>` |
| `s.to_float()` | `Result<double>` |

### T[]

| Method | Result |
|---|---|
| `xs.len`, `xs.is_empty()` | `long`, `bool` |
| `xs.push(x)`, `xs.insert(i, x)` | add elements |
| `xs.pop()`, `xs.remove(i)` | remove and return an element |
| `xs.clear()`, `xs.reverse()`, `xs.sort()` | modify in place; `sort` needs an element type that implements `Ord` |
| `xs.contains(x)`, `xs.index_of(x)` | `bool`, index or `-1` |
| `xs.first()`, `xs.last()` | element (panics if empty) |
| `xs.slice(a, b)` | `T[]` |
| `xs.join(sep)` | `string` of the formatted elements |
| `xs.map(f)`, `xs.filter(f)`, `xs.each(f)` | new list, new list, `void` |

### map[K, V]

| Method | Result |
|---|---|
| `m.len`, `m.is_empty()` | `long`, `bool` |
| `m.set(k, v)`, `m[k] = v` | insert or replace |
| `m.get(k)`, `m[k]` | value (panics if missing) |
| `m.get_or(k, default)` | value or default |
| `m.has(k)` | `bool` |
| `m.remove(k)` | `bool`: whether it was there |
| `m.keys()`, `m.values()` | lists, in insertion order |
| `m.clear()` | removes everything |

### Result<T>

`is_ok()`, `is_err()`, `unwrap()`, `unwrap_or(default)`, `error()`.

## Closures

```c
fn(int) -> int adder(int n) {
    return (int x) => x + n;       // captures n
}

fn(int) -> int add5 = adder(5);
print(add5(1));                     // 6

int[] doubled = [1, 2, 3].map((int x) => x * 2);
```

- Captures are copies taken when the lambda is created. Assigning to a captured variable inside the lambda is an error. Pass the value as a parameter or keep a local copy instead.
- A named function can be used wherever a closure is expected.
- A C function pointer parameter (`int f(int)` or `int (*f)(int)`) accepts named functions and lambdas that capture nothing. A capturing lambda needs a `fn(...)` parameter.
- Closures can be stored in variables, struct fields, lists and maps.

## Concurrency

A function that returns `Future<T>` runs on its own thread when called. `await` waits for it and returns the result.

```c
Future<long> sum_to(long n) {
    long total = 0;
    for i in 0..n { total += i; }
    return total;
}

Future<long> a = sum_to(1000000);
Future<long> b = sum_to(2000000);
print(await a + await b);
```

- Arguments are copied into the thread.
- Reference counts are atomic, so managed values can be shared safely.
- A future that's never awaited keeps running in the background, but the program doesn't wait for it before exiting.
- Programs that use futures link with `-lpthread` automatically.

## Modules

`#include "file.mxy"` brings another Moxy file into the program. Moxy resolves the path in this order:

1. next to the including file (a file never resolves to itself, so `tests/words.mxy` can include `words.mxy` from `src/`);
2. the project's `src/` and configured include directories;
3. each dependency's directory;
4. the embedded standard library (`std/...`).

Each file is included once, no matter how many times or in what order it's included, so diamonds and cycles are fine. Errors in included files report that file's name and line.

`#include <header.h>` and `#include "header.h"` are C includes, passed to the C compiler unchanged. `#define`, `#pragma` and the other directives also pass through.

A macro defined once is visible to the whole program, so modules can include each other in any order. A macro that is redefined or `#undef`'d follows C: each use sees the definition in effect where it was written. Moxy's runtime comes before your directives, so your macros never change it.

Conditional compilation works anywhere, including around declarations, inside function bodies and inside struct bodies. Two definitions of the same function or global in different branches are allowed:

```c
#ifdef DEBUG
void log(string s) { print(s); }
#else
void log(string s) { }
#endif
```

## Working with C

- **Unknown names are C.** An identifier Moxy can't find is assumed to come from a C header. If it's close to a Moxy name, Moxy warns ("did you mean"). If it doesn't exist at all, the C compiler reports it at your `.mxy` line, through `#line` directives in the generated C.
- **Typed declarations.** `extern char *getenv(const char *name);` or `int[] helper();` tell Moxy the type of a C function or a function in another file.
- **Strings.** Pass a `string` wherever C wants a `const char *`. Turn C strings into Moxy strings with `string(p)` or by assigning to a `string` variable, which copies. String literals passed to C functions stay plain C literals, so format checking keeps working.
- **Values Moxy can't see into** (`FILE *`, `size_t`, `struct stat`) flow through unchanged. Moxy refuses to turn them into lists or maps.
- **@type.** `@type Name` declares a C typedef name so the parser treats it as a type before any header is seen. This is rarely needed: common C typedefs and any `Name name` declaration are recognized automatically.
- **Headers next to your code.** `#include "native.h"` finds headers beside any `.mxy` file in the program; their directories are passed to the C compiler.
- **Types as macro arguments.** C macros that take a type work as you'd expect: `va_arg(ap, int)`, `offsetof(Point, y)`.
- **Generated C** is plain C11 with the GNU builtins `__atomic_*` and `__attribute__`, which gcc and clang support. `moxy emit file.mxy` shows it.

### C syntax Moxy doesn't parse

Moxy parses your C, so it reads only the C it understands. These extensions are not accepted in `.mxy` code. They're fine inside C headers you `#include` and in the body of a `#define`, because Moxy passes both to the C compiler untouched (a macro *used* where a declaration keyword belongs is not understood).

| Construct | Workaround |
|---|---|
| `__attribute__((...))` on declarations | declare it in a `.h` file and `#include` it; the definition can stay in Moxy |
| `_Alignas(n)` | declare the variable or struct in a `.h` file |
| `_Generic(...)` used directly in code | use it inside a `#define` macro |
| statement expressions `({ ... })` | a helper function or a block |
| designator ranges `[0 ... 9] = x` | a loop, or list each element |
| K&R function definitions `int f(a) int a; {}` | prototype-style parameters |
| `bool`, `true`, `false` as names | they're keywords, as in C23; rename the variable |
| inline assembly with operands (`asm("..." : "=r"(x))`) | put it in a C file listed under `sources` in `moxy.yaml` |

## Standard library

Include with `#include "std/<module>.mxy"`.

| Module | Contents |
|---|---|
| `std/string.mxy` | `str_len`, `str_eq`, `str_contains`, `str_starts_with`, `str_ends_with`, `join`, `pad_left`, `pad_right`, `reverse`, `count` |
| `std/math.mxy` | `abs_int`, `min_int`, `max_int`, `clamp_int`, `min_float`, `max_float`, `clamp_float`, `gcd`, `pow_int`, `sum_ints`, plus `<math.h>` |
| `std/io.mxy` | `eprint`, `eprintln`, `readln`, `read_file`, `write_file`, `append_file`, `read_lines` |
| `std/os.mxy` | `args`, `env`, `has_env`, `run` |
| `std/time.mxy` | `now_ms`, `monotonic_ms`, `sleep_ms` |
| `std/test.mxy` | `assert_eq_int`, `assert_eq_float`, `assert_eq_str`, `assert_true`, `assert_false` |
| `std/debug.mxy` | `todo`, `unreachable` |
