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

static thread_t *curr_head = NULL;
static thread_t *idle_head = NULL;

static ucontext_t scheduler_context;

static volatile sig_atomic_t scheduling_disabled = 0;

#define TIME_SLICE_MS 10;

static thred_t *pick_next(void);
static void timer_hadler(int signum);
static void install_timer(void);

void scheduler_init(void) {
    queue_init(&ready_queue);
    queue_init(&blocked_queue);
    current_thread = NULL;
    idle_thread = NULL;
    getcontext(&scheduler_context);
    install_timer();
}

void scheduler_add_ready(thread_t *t) {
    if (t == NULL) return;
    scheduler_disable();
    t->state = THREAD_READY;
    enqueue(&ready_queue, t);
    scheduler_enable();
}

void scheduler_block_current(queue_t *wait_queue) {
    thread_t *self = current_thread;
    scheduler_disable();
    self->state = THREAD_BLOCKED;
    if (wait_queue != NULL) enqueue(wait_queue, self);
    else enqueue(&blocked_queue, self);
    scheduler_enable();
    schedule();
}