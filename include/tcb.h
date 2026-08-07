#ifndef UTHREAD_TCB_H
#define UTHREAD_TCB_H

#include <ucontext.h>
#include <stddef.h>

#define UTHREAD_DEFAULT_STACK_SIZE (256 * 1024)

typedef enum {
    TS_READY,     
    TS_RUNNING,   
    TS_BLOCKED,     
    TS_ZOMBIE,      
    TS_TERMINATED    
} tstate_t;

typedef unsigned int uthread_t;
typedef void *(*uthread_func_t)(void *);

typedef struct tcb {
    uthread_t       tid;
    ucontext_t      context;
    char           *stack;
    size_t          stack_size;
    tstate_t        state;
    uthread_func_t  func;
    void           *arg;
    void           *retval;
    int             joinable;
    struct tcb     *joiner;
    struct tcb     *next;     
} tcb_t;

tcb_t *tcb_create(uthread_t tid, uthread_func_t func, void *arg, size_t stack_size);
void   tcb_destroy(tcb_t *t);

#endif