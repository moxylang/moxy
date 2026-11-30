// word count: build a text of skewed pseudo-random words, split it, count with a hash table.
// std HashMap<&str, i64> borrowing from the text (SipHash, the default hasher).

use std::collections::HashMap;
use std::fmt::Write;

fn next(x: i64) -> i64 {
    (x * 1103515245 + 12345) & 0x7fffffff
}

fn main() {
    let n = 500_000;
    let mut x: i64 = 42;
    let mut text = String::with_capacity(n * 12 + 16);
    for i in 0..n {
        x = next(x);
        let a = (x >> 8) % 20000;
        let id = a * a / 20000;
        if i > 0 {
            text.push(' ');
        }
        write!(text, "w{}", id).unwrap();
    }

    let mut counts: HashMap<&str, i64> = HashMap::new();
    for w in text.split(' ') {
        *counts.entry(w).or_insert(0) += 1;
    }

    let (mut total, mut best, mut sumsq) = (0i64, 0i64, 0i64);
    for &v in counts.values() {
        total += v;
        best = best.max(v);
        sumsq += v * v;
    }
    println!("words {} distinct {} max {} sumsq {}", total, counts.len(), best, sumsq);
}
