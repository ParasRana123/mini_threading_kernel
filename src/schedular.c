/*
 * src/scheduler.c
 *
 * Heart of the user-level thread runtime.
 * Implements a round-robin scheduler built on top of the ready/blocked
 * queues (queue.c) and the ucontext-based context switch layer (context.c).
 *
 * Expects the following to exist in include/:
 *   thread.h     - thread_t, thread_state enum, thread_self()
 *   scheduler.h  - public API declared below
 *   queue.h      - simple linked-list queue: push(), pop(), remove(), is_empty()
 *   context.h    - switch_context(from, to)
 *   common.h     - shared macros / error handling
 */

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <sys/time.h>
#include <ucontext.h>

#include "common.h"
#include "thread.h"
#include "scheduler.h"
#include "queue.h"
#include "context.h"

static queue_t ready_queue;
static queue_t blocked_queue;

static thread_t *current_thread = NULL;  
static thread_t *idle_thread    = NULL;   

static ucontext_t scheduler_context;    

static volatile sig_atomic_t scheduling_disabled = 0; 

#define TIME_SLICE_MS 10

static thread_t *pick_next(void);
static void timer_handler(int signum);
static void install_timer(void);

void scheduler_init(void)
{
    queue_init(&ready_queue);
    queue_init(&blocked_queue);

    current_thread = NULL;
    idle_thread = NULL;

    getcontext(&scheduler_context);

    install_timer();
}

void scheduler_add_ready(thread_t *t)
{
    if (t == NULL)
        return;

    scheduler_disable();
    t->state = THREAD_READY;
    enqueue(&ready_queue, t);
    scheduler_enable();
}

void scheduler_block_current(queue_t *wait_queue)
{
    thread_t *self = current_thread;

    scheduler_disable();

    self->state = THREAD_BLOCKED;

    if (wait_queue != NULL)
        enqueue(wait_queue, self);
    else
        enqueue(&blocked_queue, self);

    scheduler_enable();

    schedule();
}

static thread_t *pick_next(void)
{
    thread_t *next = dequeue(&ready_queue);

    if (next == NULL)
        return idle_thread;

    return next;
}

void schedule(void)
{
    thread_t *prev = current_thread;
    thread_t *next;

    scheduler_disable();

    if (prev != NULL && prev->state == THREAD_RUNNING) {
        prev->state = THREAD_READY;
        enqueue(&ready_queue, prev);
    }

    next = pick_next();

    if (next == NULL) {
        scheduler_enable();
        return;
    }

    next->state = THREAD_RUNNING;
    current_thread = next;

    scheduler_enable();

    if (prev == next) {
        return;
    }

    if (prev == NULL) {
        setcontext(&next->context);
    } else {
        switch_context(&prev->context, &next->context);
    }

}

thread_t *scheduler_current(void)
{
    return current_thread;
}

void scheduler_set_idle(thread_t *t)
{
    idle_thread = t;
}

void scheduler_disable(void)
{
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGALRM);
    sigprocmask(SIG_BLOCK, &mask, NULL);
    scheduling_disabled = 1;
}

void scheduler_enable(void)
{
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGALRM);
    scheduling_disabled = 0;
    sigprocmask(SIG_UNBLOCK, &mask, NULL);
}

static void timer_handler(int signum)
{
    (void)signum;

    if (scheduling_disabled)
        return;

    schedule();
}

static void install_timer(void)
{
    struct sigaction sa;
    struct itimerval timer;

    sa.sa_handler = timer_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGALRM, &sa, NULL);

    timer.it_value.tv_sec = 0;
    timer.it_value.tv_usec = TIME_SLICE_MS * 1000;
    timer.it_interval.tv_sec = 0;
    timer.it_interval.tv_usec = TIME_SLICE_MS * 1000;

    setitimer(ITIMER_REAL, &timer, NULL);
}