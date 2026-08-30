#include "uthread.h"
#include <stdio.h>
#include <stdint.h>

static volatile int g_turn = 0;
static uthread_sem_t g_sem;

static void *cpu_bound_worker(void *arg) {
    intptr_t id = (intptr_t)arg;
    for (int epoch = 0; epoch < 3; epoch++) {
        printf("[Thread %ld] Epoch %d starting busy loop (never yielding voluntarily)...\n", (long)id, epoch);

        /* Busy loop without calling uthread_yield() */
        volatile unsigned long long count = 0;
        while (count < 200000000ULL) {
            count++;
        }

        printf("[Thread %ld] Epoch %d finished.\n", (long)id, epoch);
    }
    return NULL;
}

static void *sem_sync_worker(void *arg) {
    intptr_t id = (intptr_t)arg;
    printf("[Sync Worker %ld] Waiting on semaphore...\n", (long)id);
    uthread_sem_wait(&g_sem);
    printf("[Sync Worker %ld] Acquired semaphore!\n", (long)id);
    g_turn++;
    uthread_sem_post(&g_sem);
    return NULL;
}

int main(void) {
    uthread_init();

    uthread_sem_init(&g_sem, 1);

    /* Enable preemption with 20ms quantum (20,000 microseconds) */
    uthread_enable_preemption(20000);
    printf("Preemption enabled (quantum = 20ms)\n");

    uthread_t t1, t2, s1, s2;
    uthread_create(&t1, cpu_bound_worker, (void *)(intptr_t)1);
    uthread_create(&t2, cpu_bound_worker, (void *)(intptr_t)2);
    uthread_create(&s1, sem_sync_worker, (void *)(intptr_t)1);
    uthread_create(&s2, sem_sync_worker, (void *)(intptr_t)2);

    uthread_run();

    uthread_sem_destroy(&g_sem);
    uthread_shutdown();

    printf("Preemption example completed successfully.\n");
    return 0;
}
