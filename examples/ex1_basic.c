#include "uthread.h"
#include <stdio.h>
#include <stdint.h>

static void *worker(void *arg) {
    intptr_t id = (intptr_t)arg;
    for (int i = 0; i < 5; i++) {
        printf("thread %ld: iteration %d\n", (long)id, i);
        uthread_yield();
    }
    printf("thread %ld: done\n", (long)id);
    return NULL;
}

int main(void) {
    uthread_init();
    uthread_t t1, t2, t3;
    uthread_create(&t1, worker, (void *)(intptr_t)1);
    uthread_create(&t2, worker, (void *)(intptr_t)2);
    uthread_create(&t3, worker, (void *)(intptr_t)3);
    uthread_run();
    uthread_shutdown();
    printf("main: all threads finished\n");
    return 0;
}