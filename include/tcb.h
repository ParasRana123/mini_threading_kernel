#ifndef TCB_H
#define TCB_H

#include <stddef.h>
#include <ucontext.h>
typedef unsigned long uthread_t;


/*
 * Thread entry function type
 *
 * Example:
 * void worker(void *arg)
 */
typedef void (*uthread_func_t)(void *);


/*
 * Default stack size for user-level threads
 */
#define UTHREAD_DEFAULT_STACK_SIZE (64 * 1024)


/*
 * Thread states
 *
 * Similar to kernel thread states
 */
typedef enum {

    TS_READY,        // Waiting in ready queue

    TS_RUNNING,      // Currently executing

    TS_BLOCKED,      // Waiting on mutex/semaphore/condition variable

    TS_TERMINATED    // Finished execution

} thread_state_t;



/*
 * Thread Control Block
 *
 * Stores all information required by the
 * scheduler and context switching system.
 */
typedef struct tcb {

    /*
     * Unique thread identifier
     */
    uthread_t tid;


    /*
     * Function executed by the thread
     */
    uthread_func_t func;


    /*
     * Argument passed to thread function
     */
    void *arg;


    /*
     * Current lifecycle state
     */
    thread_state_t state;


    /*
     * User allocated stack
     */
    void *stack;


    /*
     * Size of allocated stack
     */
    size_t stack_size;


    /*
     * CPU context
     *
     * Stores:
     * - registers
     * - stack pointer
     * - instruction pointer
     */
    ucontext_t context;


    /*
     * Whether another thread can join this thread
     */
    int joinable;


    /*
     * Thread waiting for this thread
     *
     * Used for join implementation
     */
    struct tcb *joiner;


    /*
     * Link pointer for queues
     *
     * Used by ready/blocked queues
     */
    struct tcb *next;


} tcb_t;



/*
 * Create a new Thread Control Block
 *
 * Allocates:
 * - TCB memory
 * - thread stack
 * - initializes state
 */
tcb_t *tcb_create(
        uthread_t tid,
        uthread_func_t func,
        void *arg,
        size_t stack_size
);



/*
 * Destroy a TCB
 *
 * Frees:
 * - stack
 * - TCB memory
 */
void tcb_destroy(tcb_t *t);

#endif