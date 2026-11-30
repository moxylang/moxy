// linked-list churn: build, reverse, sum and drop lists of nodes, again and again.

struct Node {
    value: i64,
    next: Option<Box<Node>>,
}

fn build(n: i64, seed: i64) -> Option<Box<Node>> {
    let mut head = None;
    for i in 0..n {
        head = Some(Box::new(Node { value: seed + i, next: head }));
    }
    head
}

fn reverse(mut head: Option<Box<Node>>) -> Option<Box<Node>> {
    let mut prev = None;
    while let Some(mut n) = head {
        head = n.next.take();
        n.next = prev;
        prev = Some(n);
    }
    prev
}

fn sum(head: &Option<Box<Node>>) -> i64 {
    let mut total = 0;
    let mut cur = head;
    while let Some(n) = cur {
        total += n.value;
        cur = &n.next;
    }
    total
}

// the derived drop recurses once per node and would overflow the stack on long lists
fn drop_list(mut head: Option<Box<Node>>) {
    while let Some(mut n) = head {
        head = n.next.take();
    }
}

fn main() {
    let mut checksum = 0i64;
    for round in 0..400 {
        let list = reverse(build(10000, round));
        checksum += sum(&list) % 1000003;
        drop_list(list);
    }
    println!("checksum {}", checksum);
}
