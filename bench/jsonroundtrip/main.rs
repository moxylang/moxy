// JSON round trip: build a document, serialize it, parse it back, serialize again, compare.
// Minimal JSON: no whitespace, no string escapes, integer numbers only.
// An enum tree of owned Strings and Vecs; everything is freed by drop.

use std::fmt::Write;

enum Json {
    Null,
    True,
    False,
    Num(i64),
    Str(String),
    Arr(Vec<Json>),
    Obj(Vec<(String, Json)>),
}

fn record(i: i64) -> Json {
    let tags = (0..=i % 5).map(|t| Json::Str(format!("tag{}", (i + t) % 17))).collect();
    let meta = Json::Obj(vec![
        ("x".to_string(), Json::Null),
        ("y".to_string(), Json::Num(i * 31 % 1000)),
    ]);
    Json::Obj(vec![
        ("id".to_string(), Json::Num(i)),
        ("name".to_string(), Json::Str(format!("item number {}", i))),
        ("ok".to_string(), if i % 3 == 0 { Json::True } else { Json::False }),
        ("score".to_string(), Json::Num(i * 7 - 1000)),
        ("tags".to_string(), Json::Arr(tags)),
        ("meta".to_string(), meta),
    ])
}

fn write(j: &Json, out: &mut String) {
    match j {
        Json::Null => out.push_str("null"),
        Json::True => out.push_str("true"),
        Json::False => out.push_str("false"),
        Json::Num(n) => write!(out, "{}", n).unwrap(),
        Json::Str(s) => {
            out.push('"');
            out.push_str(s);
            out.push('"');
        }
        Json::Arr(items) => {
            out.push('[');
            for (i, v) in items.iter().enumerate() {
                if i > 0 {
                    out.push(',');
                }
                write(v, out);
            }
            out.push(']');
        }
        Json::Obj(items) => {
            out.push('{');
            for (i, (k, v)) in items.iter().enumerate() {
                if i > 0 {
                    out.push(',');
                }
                out.push('"');
                out.push_str(k);
                out.push_str("\":");
                write(v, out);
            }
            out.push('}');
        }
    }
}

fn serialize(j: &Json) -> String {
    let mut out = String::new();
    write(j, &mut out);
    out
}

struct Parser<'a> {
    src: &'a [u8],
    pos: usize,
}

impl<'a> Parser<'a> {
    fn quoted(&mut self) -> &'a str {
        self.pos += 1;
        let start = self.pos;
        while self.src[self.pos] != b'"' {
            self.pos += 1;
        }
        let s = std::str::from_utf8(&self.src[start..self.pos]).unwrap();
        self.pos += 1;
        s
    }

    fn value(&mut self) -> Json {
        let c = self.src[self.pos];
        match c {
            b'n' => { self.pos += 4; Json::Null }
            b't' => { self.pos += 4; Json::True }
            b'f' => { self.pos += 5; Json::False }
            b'"' => Json::Str(self.quoted().to_string()),
            b'[' => {
                let mut items = Vec::new();
                self.pos += 1;
                if self.src[self.pos] == b']' {
                    self.pos += 1;
                    return Json::Arr(items);
                }
                loop {
                    items.push(self.value());
                    let d = self.src[self.pos];
                    self.pos += 1;
                    if d == b']' {
                        break;
                    }
                }
                Json::Arr(items)
            }
            b'{' => {
                let mut items = Vec::new();
                self.pos += 1;
                if self.src[self.pos] == b'}' {
                    self.pos += 1;
                    return Json::Obj(items);
                }
                loop {
                    let k = self.quoted().to_string();
                    self.pos += 1;
                    items.push((k, self.value()));
                    let d = self.src[self.pos];
                    self.pos += 1;
                    if d == b'}' {
                        break;
                    }
                }
                Json::Obj(items)
            }
            _ => {
                let mut sign = 1;
                if c == b'-' {
                    sign = -1;
                    self.pos += 1;
                }
                let mut n = 0i64;
                while self.pos < self.src.len() && self.src[self.pos].is_ascii_digit() {
                    n = n * 10 + (self.src[self.pos] - b'0') as i64;
                    self.pos += 1;
                }
                Json::Num(sign * n)
            }
        }
    }
}

fn main() {
    let doc = Json::Arr((0..2000).map(record).collect());
    let first = serialize(&doc);
    drop(doc);
    let mut bytes = 0usize;
    let mut same = true;
    for _ in 0..40 {
        let back = Parser { src: first.as_bytes(), pos: 0 }.value();
        let again = serialize(&back);
        bytes += again.len();
        if again != first {
            same = false;
        }
    }
    println!("bytes {} roundtrip {}", bytes, if same { "ok" } else { "MISMATCH" });
}
