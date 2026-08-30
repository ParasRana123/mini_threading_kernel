#include "uthread.h"
#include <stdio.h>
#include <stdint.h>

#define BUFFER_SIZE 4
#define TOTAL_ITEMS 12

typedef struct {
    int             buffer[BUFFER_SIZE];
    int             count;
    int             in;
    int             out;
    uthread_mutex_t mutex;
    uthread_cond_t  not_empty;
    uthread_cond_t  not_full;
} bounded_buffer_t;

static bounded_buffer_t bb;

static void *producer(void *arg) {
    intptr_t id = (intptr_t)arg;
    for (int i = 0; i < TOTAL_ITEMS / 2; i++) {
        int item = (int)(id * 100 + i);

        uthread_mutex_lock(&bb.mutex);
        while (bb.count == BUFFER_SIZE) {
            printf("[Producer %ld] Buffer full, waiting...\n", (long)id);
            uthread_cond_wait(&bb.not_full, &bb.mutex);
        }

        bb.buffer[bb.in] = item;
        bb.in = (bb.in + 1) % BUFFER_SIZE;
        bb.count++;
        printf("[Producer %ld] Produced item %d (count: %d)\n", (long)id, item, bb.count);

        uthread_cond_signal(&bb.not_empty);
        uthread_mutex_unlock(&bb.mutex);

        uthread_yield();
    }
    return NULL;
}

static void *consumer(void *arg) {
    intptr_t id = (intptr_t)arg;
    for (int i = 0; i < TOTAL_ITEMS / 2; i++) {
        uthread_mutex_lock(&bb.mutex);
        while (bb.count == 0) {
            printf("[Consumer %ld] Buffer empty, waiting...\n", (long)id);
            uthread_cond_wait(&bb.not_empty, &bb.mutex);
        }

        int item = bb.buffer[bb.out];
        bb.out = (bb.out + 1) % BUFFER_SIZE;
        bb.count--;
        printf("[Consumer %ld] Consumed item %d (count: %d)\n", (long)id, item, bb.count);

        uthread_cond_signal(&bb.not_full);
        uthread_mutex_unlock(&bb.mutex);

        uthread_yield();
    }
    return NULL;
}

int main(void) {
    uthread_init();

    bb.count = 0;
    bb.in = 0;
    bb.out = 0;
    uthread_mutex_init(&bb.mutex);
    uthread_cond_init(&bb.not_empty);
    uthread_cond_init(&bb.not_full);

    uthread_t p1, p2, c1, c2;
    uthread_create(&p1, producer, (void *)(intptr_t)1);
    uthread_create(&p2, producer, (void *)(intptr_t)2);
    uthread_create(&c1, consumer, (void *)(intptr_t)1);
    uthread_create(&c2, consumer, (void *)(intptr_t)2);

    uthread_run();

    uthread_mutex_destroy(&bb.mutex);
    uthread_cond_destroy(&bb.not_empty);
    uthread_cond_destroy(&bb.not_full);
    uthread_shutdown();

    printf("Producer-Consumer example completed successfully.\n");
    return 0;
}
