#include "sync.h"
#include "scheduler.h"
#include <stddef.h>

int uthread_mutex_init(uthread_mutex_t *m) {
    if (!m) return -1;
    m->locked = 0;
    m->owner  = NULL;
    queue_init(&m->waiters);
    return 0;
}

int uthread_mutex_lock(uthread_mutex_t *m) {
    if (!m) return -1;
    scheduler_disable_signal();
    tcb_t *self = scheduler_current();

    while (m->locked) {
        queue_push(&m->waiters, self);
        scheduler_yield_to_next(TS_BLOCKED);
        scheduler_disable_signal();
    }

    m->locked = 1;
    m->owner  = self;
    scheduler_enable_signal();
    return 0;
}

int uthread_mutex_trylock(uthread_mutex_t *m) {
    if (!m) return -1;
    scheduler_disable_signal();
    if (m->locked) {
        scheduler_enable_signal();
        return -1;
    }
    m->locked = 1;
    m->owner  = scheduler_current();
    scheduler_enable_signal();
    return 0;
}

int uthread_mutex_unlock(uthread_mutex_t *m) {
    if (!m) return -1;
    scheduler_disable_signal();
    if (!m->locked) {
        scheduler_enable_signal();
        return -1;
    }

    m->locked = 0;
    m->owner  = NULL;
    tcb_t *waiter = queue_pop(&m->waiters);
    if (waiter) {
        scheduler_add_ready(waiter);
    }
    scheduler_enable_signal();
    return 0;
}

int uthread_mutex_destroy(uthread_mutex_t *m) {
    if (!m) return -1;
    scheduler_disable_signal();
    if (m->locked || !queue_empty(&m->waiters)) {
        scheduler_enable_signal();
        return -1;
    }
    scheduler_enable_signal();
    return 0;
}

int uthread_sem_init(uthread_sem_t *s, int value) {
    if (!s || value < 0) return -1;
    s->value = value;
    queue_init(&s->waiters);
    return 0;
}

int uthread_sem_wait(uthread_sem_t *s) {
    if (!s) return -1;
    scheduler_disable_signal();
    tcb_t *self = scheduler_current();

    s->value--;
    if (s->value < 0) {
        queue_push(&s->waiters, self);
        scheduler_yield_to_next(TS_BLOCKED);
    }

    scheduler_enable_signal();
    return 0;
}

int uthread_sem_post(uthread_sem_t *s) {
    if (!s) return -1;
    scheduler_disable_signal();
    s->value++;
    if (s->value <= 0) {
        tcb_t *w = queue_pop(&s->waiters);
        if (w) {
            scheduler_add_ready(w);
        }
    }
    scheduler_enable_signal();
    return 0;
}

int uthread_sem_destroy(uthread_sem_t *s) {
    if (!s) return -1;
    scheduler_disable_signal();
    if (!queue_empty(&s->waiters)) {
        scheduler_enable_signal();
        return -1;
    }
    scheduler_enable_signal();
    return 0;
}

int uthread_cond_init(uthread_cond_t *c) {
    if (!c) return -1;
    queue_init(&c->waiters);
    return 0;
}

int uthread_cond_wait(uthread_cond_t *c, uthread_mutex_t *m) {
    if (!c || !m) return -1;
    scheduler_disable_signal();
    tcb_t *self = scheduler_current();
    if (!self) {
        scheduler_enable_signal();
        return -1;
    }

    /* Enqueue caller to condition variable wait queue */
    queue_push(&c->waiters, self);

    /* Atomically release mutex while signals remain blocked */
    m->locked = 0;
    m->owner  = NULL;
    tcb_t *m_waiter = queue_pop(&m->waiters);
    if (m_waiter) {
        scheduler_add_ready(m_waiter);
    }

    /* Yield current thread in TS_BLOCKED state */
    scheduler_yield_to_next(TS_BLOCKED);

    /* Once woken up and scheduled, restore signal state and reacquire mutex */
    scheduler_enable_signal();
    uthread_mutex_lock(m);

    return 0;
}

int uthread_cond_signal(uthread_cond_t *c) {
    if (!c) return -1;
    scheduler_disable_signal();
    tcb_t *w = queue_pop(&c->waiters);
    if (w) {
        scheduler_add_ready(w);
    }
    scheduler_enable_signal();
    return 0;
}

int uthread_cond_broadcast(uthread_cond_t *c) {
    if (!c) return -1;
    scheduler_disable_signal();
    tcb_t *w;
    while ((w = queue_pop(&c->waiters)) != NULL) {
        scheduler_add_ready(w);
    }
    scheduler_enable_signal();
    return 0;
}

int uthread_cond_destroy(uthread_cond_t *c) {
    if (!c) return -1;
    scheduler_disable_signal();
    if (!queue_empty(&c->waiters)) {
        scheduler_enable_signal();
        return -1;
    }
    scheduler_enable_signal();
    return 0;
}