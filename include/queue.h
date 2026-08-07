#ifndef QUEUE_H
#define QUEUE_H

#include "tcb.h"

typedef struct tqueue {

    tcb_t *head;

    tcb_t *tail;

    int count;

} tqueue_t;

void queue_init(tqueue_t *q);

void queue_push(tqueue_t *q, tcb_t *t);

tcb_t *queue_pop(tqueue_t *q);

int queue_empty(tqueue_t *q);

void queue_remove(tqueue_t *q, tcb_t *t);

#endif