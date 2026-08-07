#ifndef UTHREAD_H
#define UTHREAD_H

#include "tcb.h"
#include "sync.h"

int uthread_init(void);

int uthread_create(uthread_t *tid_out, uthread_func_t func, void *arg);

void uthread_yield(void);

void uthread_exit(void *retval) __attribute__((noreturn));

int uthread_join(uthread_t tid, void **retval);

uthread_t uthread_self(void);

void uthread_enable_preemption(int quantum_usec);
void uthread_disable_preemption(void);

int uthread_run(void);

void uthread_shutdown(void);

#endif