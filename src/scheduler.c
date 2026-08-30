#include "scheduler.h"
#include "queue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/time.h>

#define MAX_THREADS      1024
#define SCHED_STACK_SIZE (256 * 1024)

static tqueue_t    ready_q;
static tcb_t       *all_threads[MAX_THREADS];
static int          all_count = 0;

static tcb_t        *current = NULL;
static ucontext_t    sched_ctx;
static ucontext_t    main_ctx;
static char          *sched_stack = NULL;
static uthread_t     tid_counter = 1;

static int           preemption_enabled = 0;
static int           quantum_usec = 0;

static void scheduler_loop(void);

void scheduler_init(void)
{
    queue_init(&ready_q);
    all_count   = 0;
    current     = NULL;
    tid_counter = 1;
    preemption_enabled = 0;
    quantum_usec = 0;

    if (!sched_stack) {
        sched_stack = malloc(SCHED_STACK_SIZE);
    }
    getcontext(&sched_ctx);
    sched_ctx.uc_stack.ss_sp   = sched_stack;
    sched_ctx.uc_stack.ss_size = SCHED_STACK_SIZE;
    sched_ctx.uc_link          = NULL;
    makecontext(&sched_ctx, scheduler_loop, 0);
}

void scheduler_cleanup(void)
{
    scheduler_disable_preemption();

    for (int i = 0; i < all_count; i++) {
        if (all_threads[i]) {
            tcb_destroy(all_threads[i]);
            all_threads[i] = NULL;
        }
    }
    all_count = 0;
    queue_init(&ready_q);
    current = NULL;

    if (sched_stack) {
        free(sched_stack);
        sched_stack = NULL;
    }
}

uthread_t scheduler_alloc_tid(void)
{
    return tid_counter++;
}

void scheduler_register(tcb_t *t)
{
    if (all_count < MAX_THREADS) {
        all_threads[all_count++] = t;
    } else {
        fprintf(stderr, "[uthread] too many threads (max %d)\n", MAX_THREADS);
    }
}

tcb_t *scheduler_find(uthread_t tid)
{
    for (int i = 0; i < all_count; i++) {
        if (all_threads[i] && all_threads[i]->tid == tid) {
            return all_threads[i];
        }
    }
    return NULL;
}

tcb_t *scheduler_current(void)
{
    return current;
}

int scheduler_thread_count(void)
{
    return all_count;
}

void scheduler_add_ready(tcb_t *t)
{
    t->state = TS_READY;
    queue_push(&ready_q, t);
}

void scheduler_yield_to_next(tstate_t new_state_for_current)
{
    tcb_t *self = current;
    if (!self) return;

    self->state = new_state_for_current;
    if (new_state_for_current == TS_READY) {
        queue_push(&ready_q, self);
    }
    swapcontext(&self->context, &sched_ctx);
}

static int any_thread_alive(void)
{
    for (int i = 0; i < all_count; i++) {
        if (!all_threads[i]) continue;
        tstate_t s = all_threads[i]->state;
        if (s == TS_READY || s == TS_RUNNING || s == TS_BLOCKED) {
            return 1;
        }
    }
    return 0;
}

static void scheduler_loop(void)
{
    for (;;) {
        if (queue_empty(&ready_q)) {
            if (!any_thread_alive()) {
                scheduler_disable_preemption();
                current = NULL;
                setcontext(&main_ctx);
            }

            int blocked_count = 0;
            for (int i = 0; i < all_count; i++) {
                if (all_threads[i] && all_threads[i]->state == TS_BLOCKED) {
                    blocked_count++;
                }
            }

            if (blocked_count > 0) {
                fprintf(stderr,
                    "[uthread] scheduler: no ready thread but %d thread(s) still "
                    "blocked -- likely deadlock\n", blocked_count);
            }

            scheduler_disable_preemption();
            current = NULL;
            setcontext(&main_ctx);
        }

        tcb_t *next = queue_pop(&ready_q);
        current = next;
        next->state = TS_RUNNING;
        swapcontext(&sched_ctx, &next->context);
    }
}

void scheduler_run(void)
{
    if (preemption_enabled && quantum_usec > 0) {
        struct itimerval timer;
        timer.it_value.tv_sec  = quantum_usec / 1000000;
        timer.it_value.tv_usec = quantum_usec % 1000000;
        timer.it_interval      = timer.it_value;
        setitimer(ITIMER_REAL, &timer, NULL);
    }

    swapcontext(&main_ctx, &sched_ctx);
    current = NULL;
}

static void alarm_handler(int signo)
{
    (void)signo;
    if (current) {
        scheduler_yield_to_next(TS_READY);
    }
}

void scheduler_enable_preemption(int usec)
{
    quantum_usec = usec;
    preemption_enabled = 1;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = alarm_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGALRM, &sa, NULL);

    struct itimerval timer;
    timer.it_value.tv_sec  = usec / 1000000;
    timer.it_value.tv_usec = usec % 1000000;
    timer.it_interval      = timer.it_value;
    setitimer(ITIMER_REAL, &timer, NULL);
}

void scheduler_disable_preemption(void)
{
    preemption_enabled = 0;
    struct itimerval timer;
    memset(&timer, 0, sizeof(timer));
    setitimer(ITIMER_REAL, &timer, NULL);
    signal(SIGALRM, SIG_DFL);
}

void scheduler_disable_signal(void)
{
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGALRM);
    sigprocmask(SIG_BLOCK, &set, NULL);
}

void scheduler_enable_signal(void)
{
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGALRM);
    sigprocmask(SIG_UNBLOCK, &set, NULL);
}
