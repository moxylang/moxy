/* linked-list churn: build, reverse, sum and drop lists of nodes, again and again. */
#include <stdio.h>
#include <stdlib.h>

typedef struct Node Node;
struct Node {
    long value;
    Node *next;
};

static Node *build(int n, long seed) {
    Node *head = NULL;
    for (int i = 0; i < n; i++) {
        Node *node = malloc(sizeof(Node));
        node->value = seed + i;
        node->next = head;
        head = node;
    }
    return head;
}

static Node *reverse(Node *head) {
    Node *prev = NULL;
    Node *cur = head;
    while (cur) {
        Node *nxt = cur->next;
        cur->next = prev;
        prev = cur;
        cur = nxt;
    }
    return prev;
}

static long sum(Node *head) {
    long total = 0;
    for (Node *cur = head; cur; cur = cur->next) total += cur->value;
    return total;
}

static void drop(Node *head) {
    while (head) {
        Node *nxt = head->next;
        free(head);
        head = nxt;
    }
}

int main(void) {
    long checksum = 0;
    for (int round = 0; round < 400; round++) {
        Node *list = build(10000, round);
        list = reverse(list);
        checksum += sum(list) % 1000003;
        drop(list);
    }
    printf("checksum %ld\n", checksum);
    return 0;
}
