#include <stddef.h>
#include <queue.h>

void queue_init(tqueue_t *q) {
    q->head = q->tail = NULL;
    q->cout = 0;
}

void queue_push(tqueue_t *q , tcb_t *t) {
    t->next = NULL;
    if(q->tail) q->tail->next = t;
    else q->head = t;
    q->tail = t;
    q->cout++;
}

tcb_t *queue_pop(tqueue_t *q) {
    if(!q->head) return NULL;
    tcb_t *t = q->head;
    q->head = t->next;
    if(!q->head) q->tail = NULL;
    t->next = NULL;
    q->cout--;
    return t;
}

int queue_empty(tqueue_t *q) {
    return q->head == NULL;
}

void queue_remove(tqueue_t *q , tcb_t *t) {
    tcb_t *prev = NULL , *curr = q->head;
    while(curr) {
        if(curr == t) {
            if(prev) prev->next = curr->next;
            else q->head = curr->next;
            if(curr == q->tail) q->tail = prev;
            curr->next = NULL;
            q->cout--;
            return;
        }
        prev = curr;
        curr = curr->next;
    }
}