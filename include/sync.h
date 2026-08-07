#ifndef UTHREAD_SYNC_H
#define UTHREAD_SYNC_H

#include "queue.h"

typedef struct {
    int      locked;
    tcb_t   *owner;
    tqueue_t waiters;
} uthread_mutex_t;

int uthread_mutex_init(uthread_mutex_t *m);
int uthread_mutex_lock(uthread_mutex_t *m);
int uthread_mutex_trylock(uthread_mutex_t *m);
int uthread_mutex_unlock(uthread_mutex_t *m);
int uthread_mutex_destroy(uthread_mutex_t *m);

typedef struct {
    int      value;
    tqueue_t waiters;
} uthread_sem_t;

int uthread_sem_init(uthread_sem_t *s, int value);
int uthread_sem_wait(uthread_sem_t *s);
int uthread_sem_post(uthread_sem_t *s);
int uthread_sem_destroy(uthread_sem_t *s);

typedef struct {
    tqueue_t waiters;
} uthread_cond_t;

int uthread_cond_init(uthread_cond_t *c);
int uthread_cond_wait(uthread_cond_t *c, uthread_mutex_t *m);
int uthread_cond_signal(uthread_cond_t *c);
int uthread_cond_broadcast(uthread_cond_t *c);
int uthread_cond_destroy(uthread_cond_t *c);

#endif 