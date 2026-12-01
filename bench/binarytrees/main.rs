// binary-trees: allocate and walk many short-lived complete trees.
// Box per node, dropped by scope exit.

struct Tree {
    left: Option<Box<Tree>>,
    right: Option<Box<Tree>>,
}

fn make(depth: i32) -> Box<Tree> {
    if depth > 0 {
        Box::new(Tree { left: Some(make(depth - 1)), right: Some(make(depth - 1)) })
    } else {
        Box::new(Tree { left: None, right: None })
    }
}

fn check(t: &Tree) -> i64 {
    match (&t.left, &t.right) {
        (Some(l), Some(r)) => 1 + check(l) + check(r),
        _ => 1,
    }
}

fn main() {
    let min_depth = 4;
    let max_depth = 16;
    let stretch = max_depth + 1;
    println!("stretch tree of depth {} check: {}", stretch, check(&make(stretch)));

    let long_lived = make(max_depth);

    let mut d = min_depth;
    while d <= max_depth {
        let iters = 1 << (max_depth - d + min_depth);
        let mut total = 0i64;
        for _ in 0..iters {
            total += check(&make(d));
        }
        println!("{} trees of depth {} check: {}", iters, d, total);
        d += 4;
    }
    println!("long lived tree of depth {} check: {}", max_depth, check(&long_lived));
}
