#include "uthread.h"
#include <stdio.h>

void *worker(void *arg) {
    long id = (long)arg;
    for (int i = 0; i < 5; i++) {
        printf("thread %ld: iteration %d\n", id, i);
        uthread_yield();
    }
    printf("thread %ld: done\n", id);
    return NULL;
}

int main(void) {
    uthread_init();
    uthread_t t1, t2, t3;
    uthread_create(&t1, worker, (void *)1);
    uthread_create(&t2, worker, (void *)2);
    uthread_create(&t3, worker, (void *)3);
    uthread_run();
    uthread_shutdown();
    printf("main: all threads finished\n");
    return 0;
}