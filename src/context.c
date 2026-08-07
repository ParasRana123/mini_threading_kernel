#include "context.h"
#include "scheduler.h"
#include <stdlib.h>

void uthread_exit(void *retval);
static void trampoline(void){
    tcb_t *self = scheduler_current();
    void  *ret  = NULL;
    if (self && self->func) {
        ret = self->func(self->arg);
    }
    uthread_exit(ret);
}

void context_init(tcb_t *t, void (*entry)(void)) {
    getcontext(&t->context);
    t->context.uc_stack.ss_sp   = t->stack;
    t->context.uc_stack.ss_size = t->stack_size;
    t->context.uc_link          = NULL;
    makecontext(&t->context, entry ? entry : trampoline, 0);
}