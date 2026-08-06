#include <tcb.h>
#include <stdlib.h>
#include <string.h>

tcb_t *tcb_create(uthread_t tid , uthread_func_t func , void *arg , size_t stack_size) {
    tcb_t *t = calloc(1, sizeof(tcb_t));
    if(!t) return NULL;
    t->tid = tid;
    t->func = func;
    t->arg = arg;
    t->state = TS_READY;
    t->joinable = 1;
    t->stack_size = stack_size ? stack_size : UTHREAD_DEFAULT_STACK_SIZE;
    t->stack = malloc(t->stack_size);
    if(!t->stack) {
        free(t);
        return NULL;
    }
    return t;
}

void tcb_destroy(tcb_t *t) {
    if(!t) return;
    free(t->stack);
    free(t);
}