// Programs offered in the example picker, and `neighbors`: files placed next
// to the editor's main.mxy so `#include "math.mxy"` resolves.

import async from "../../examples/async.mxy" with { type: "text" }
import ccompat from "../../examples/ccompat.mxy" with { type: "text" }
import features from "../../examples/features.mxy" with { type: "text" }
import lambda from "../../examples/lambda.mxy" with { type: "text" }
import math from "../../examples/math.mxy" with { type: "text" }
import memory from "../../examples/memory.mxy" with { type: "text" }
import mixed from "../../examples/mixed.mxy" with { type: "text" }
import stdlib from "../../examples/stdlib.mxy" with { type: "text" }

export type Example = {
  name: string
  source: string
}

export const neighbors: Record<string, string> = { "math.mxy": math }

const hello = `struct Point {
    int x;
    int y;
}

string describe(Point p) {
    return "(\\(p.x), \\(p.y))";
}

int main() {
    Point[] points = [Point{1, 2}, Point{3, 4}];
    points.push(Point{5, 6});
    for p in points {
        print(describe(p));
    }
    map[string, int] ages = {"ada": 36, "grace": 85};
    print("grace is \\(ages["grace"])");
    return 0;
}
`

export const examples: Example[] = [
  { name: "hello", source: hello },
  { name: "features", source: features },
  { name: "memory", source: memory },
  { name: "lambda", source: lambda },
  { name: "async", source: async },
  { name: "stdlib", source: stdlib },
  { name: "mixed", source: mixed },
  { name: "ccompat", source: ccompat },
]
