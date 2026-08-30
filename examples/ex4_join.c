#include "uthread.h"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct {
    int input;
    long long result;
} task_result_t;

static void *compute_fibonacci(void *arg) {
    int n = (int)(intptr_t)arg;
    task_result_t *res = malloc(sizeof(task_result_t));
    res->input = n;

    if (n <= 0) {
        res->result = 0;
    } else if (n == 1) {
        res->result = 1;
    } else {
        long long a = 0, b = 1;
        for (int i = 2; i <= n; i++) {
            long long temp = a + b;
            a = b;
            b = temp;
            uthread_yield();
        }
        res->result = b;
    }

    printf("[Worker] Computed fibonacci(%d) = %lld\n", n, res->result);
    return (void *)res;
}

static void *compute_sum_squares(void *arg) {
    int n = (int)(intptr_t)arg;
    long long sum = 0;
    for (int i = 1; i <= n; i++) {
        sum += (long long)i * i;
        uthread_yield();
    }
    printf("[Worker] Computed sum of squares(1..%d) = %lld\n", n, sum);
    return (void *)(intptr_t)sum;
}

static void *coordinator(void *arg) {
    (void)arg;
    uthread_t t1, t2, t3;
    void *ret1 = NULL;
    void *ret2 = NULL;
    void *ret3 = NULL;

    printf("[Coordinator] Spawning workers...\n");
    uthread_create(&t1, compute_fibonacci, (void *)(intptr_t)10);
    uthread_create(&t2, compute_fibonacci, (void *)(intptr_t)20);
    uthread_create(&t3, compute_sum_squares, (void *)(intptr_t)100);

    printf("[Coordinator] Joining worker 1...\n");
    uthread_join(t1, &ret1);
    task_result_t *res1 = (task_result_t *)ret1;
    printf("[Coordinator] Worker 1 returned fib(%d) = %lld\n", res1->input, res1->result);
    free(res1);

    printf("[Coordinator] Joining worker 2...\n");
    uthread_join(t2, &ret2);
    task_result_t *res2 = (task_result_t *)ret2;
    printf("[Coordinator] Worker 2 returned fib(%d) = %lld\n", res2->input, res2->result);
    free(res2);

    printf("[Coordinator] Joining worker 3...\n");
    uthread_join(t3, &ret3);
    printf("[Coordinator] Worker 3 returned sum of squares = %lld\n", (long long)(intptr_t)ret3);

    return NULL;
}

int main(void) {
    uthread_init();

    uthread_t coord;
    uthread_create(&coord, coordinator, NULL);

    uthread_run();
    uthread_shutdown();

    printf("Join example completed successfully.\n");
    return 0;
}
