# API reference

## tests/doc/part.mxy

### struct `Point`

```moxy
struct Point
```

A point in the plane.

**fields**

- `int x`
- `int y` - The vertical coordinate.

### function `point_norm`

```moxy
int point_norm(Point p)
```

Distance from the origin, squared.

Takes a `Point` by value.


## tests/doc/sample.mxy

### ref struct `Node`

```moxy
ref struct Node
```

Reference counted tree node.

Children are owned by the parent.

**fields**

- `int value`
- `Node* next`

### struct `Pair`

```moxy
struct Pair<T>
```

Something that holds two values of one type.

**fields**

- `T first`
- `T second`

### enum `Shape`

```moxy
enum Shape
```

How a shape is built.

- `Circle` has a radius
- `Rect` has two sides

**variants**

- `Circle(double radius)` - Round.
- `Rect(double w, double h)`
- `Empty`

### enum `Maybe`

```moxy
enum Maybe<T>
```

A generic option-like wrapper.

**variants**

- `Some(T value)`
- `Nothing`

### C enum `color`

```moxy
enum color
```

Colors with C enum values.

**enumerators**

- `RED = 1`
- `GREEN`

### function `biggest`

```moxy
T biggest<T: Ord>(T a, T b)
```

Largest of two values.

### function `total`

```moxy
int total(Point[] pts, map[string, int] seen, fn(int) -> int visit)
```

Sums the points of a list.

### namespace `geo`

Math helpers.

### function `geo::area`

```moxy
double area(double w, double h)
```

Area of a rectangle.

### struct `geo::Vec`

```moxy
struct Vec
```

A vector in the namespace.

**fields**

- `double dx`
- `double dy`

### function `undocumented`

```moxy
int undocumented()
```

### variable `answer`

```moxy
int answer
```

The answer.

### function `load_point`

```moxy
async Point load_point(int x)
```

Makes a point, as an async call.

