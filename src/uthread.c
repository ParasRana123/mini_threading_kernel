#include "uthread.h"
#include "scheduler.h"
#include "context.h"
#include <stdio.h>
#include <stdlib.h>

static int g_initialized = 0;

int uthread_init(void) {
    if (g_initialized) return 0;
    scheduler_init();
    g_initialized = 1;
    return 0;
}

int uthread_create(uthread_t *tid_out, uthread_func_t func, void *arg) {
    if (!g_initialized) {
        uthread_init();
    }
    if (!func) return -1;

    uthread_t tid = scheduler_alloc_tid();
    tcb_t *t = tcb_create(tid, func, arg, 0);
    if (!t) return -1;

    context_init(t, NULL);
    scheduler_register(t);
    scheduler_add_ready(t);

    if (tid_out) {
        *tid_out = tid;
    }
    return 0;
}

void uthread_yield(void) {
    scheduler_yield_to_next(TS_READY);
}

uthread_t uthread_self(void) {
    tcb_t *c = scheduler_current();
    return c ? c->tid : (uthread_t)-1;
}

void uthread_exit(void *retval) {
    scheduler_disable_signal();
    tcb_t *self = scheduler_current();
    if (!self) {
        scheduler_enable_signal();
        exit(0);
    }

    self->retval = retval;
    if (self->joiner) {
        scheduler_add_ready(self->joiner);
        self->joiner = NULL;
    }

    scheduler_yield_to_next(self->joinable ? TS_ZOMBIE : TS_TERMINATED);

    /* Unreachable loop in case yield returns unexpectedly */
    for (;;) { }
}

int uthread_join(uthread_t tid, void **retval) {
    scheduler_disable_signal();
    tcb_t *target = scheduler_find(tid);
    tcb_t *self   = scheduler_current();

    if (!target || target == self) {
        scheduler_enable_signal();
        return -1;
    }

    if (target->state == TS_TERMINATED || !target->joinable) {
        scheduler_enable_signal();
        return -1;
    }

    if (target->joiner != NULL && target->joiner != self) {
        scheduler_enable_signal();
        return -1;
    }

    while (target->state != TS_ZOMBIE && target->state != TS_TERMINATED) {
        target->joiner = self;
        scheduler_yield_to_next(TS_BLOCKED);
        scheduler_disable_signal();
    }

    if (target->state == TS_ZOMBIE) {
        if (retval) {
            *retval = target->retval;
        }
        target->state = TS_TERMINATED;
        scheduler_enable_signal();
        return 0;
    }

    scheduler_enable_signal();
    return -1;
}

void uthread_enable_preemption(int quantum_usec) {
    scheduler_enable_preemption(quantum_usec);
}

void uthread_disable_preemption(void) {
    scheduler_disable_preemption();
}

int uthread_run(void) {
    if (!g_initialized) return -1;
    scheduler_run();
    return 0;
}

void uthread_shutdown(void) {
    scheduler_disable_preemption();
    scheduler_cleanup();
    g_initialized = 0;
}