// C twin of bench/list_churn.sqt: malloc per item, free on dequeue and at the end.
#include <stdio.h>
#include <stdlib.h>
typedef struct Item { int value; struct Item *next; } Item;
int main(void) {
    Item *head = malloc(sizeof(Item)); head->value = 0; head->next = NULL;
    Item *tail = head;
    int size = 1; long sum = 0;
    for (int i = 1; i <= 10000000; ++i) {
        Item *item = malloc(sizeof(Item)); item->value = i; item->next = NULL;
        tail->next = item; tail = item; ++size;
        if (size > 1000) { sum += head->value; Item *old = head; head = head->next; free(old); --size; }
        if (i % 1000 == 0) {
            Item *c = head;
            for (int steps = 1; steps < size; ++steps) { c = c->next; sum += c->value; }
        }
    }
    while (head) { Item *n = head->next; free(head); head = n; }
    printf("%ld\n", sum);
    return 0;
}
