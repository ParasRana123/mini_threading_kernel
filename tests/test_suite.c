#include "uthread.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

static int g_test_passed = 0;
static int g_test_failed = 0;

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        printf("  [FAIL] Line %d: %s (%s)\n", __LINE__, msg, #cond); \
        g_test_failed++; \
    } \
} while (0)

#define RUN_TEST(name) do { \
    printf("Running %s...\n", #name); \
    int before_failed = g_test_failed; \
    name(); \
    if (g_test_failed == before_failed) { \
        printf("  [PASS] %s\n", #name); \
        g_test_passed++; \
    } \
} while (0)

/* ========================================================================= */
/* Test 1: Basic Cooperative Scheduling                                      */
/* ========================================================================= */
static int t1_log[6];
static int t1_log_idx = 0;

static void *t1_worker(void *arg) {
    intptr_t id = (intptr_t)arg;
    for (int i = 0; i < 2; i++) {
        t1_log[t1_log_idx++] = (int)id;
        uthread_yield();
    }
    return NULL;
}

static void test_basic_cooperative(void) {
    uthread_init();
    t1_log_idx = 0;

    uthread_t th1, th2, th3;
    uthread_create(&th1, t1_worker, (void *)(intptr_t)1);
    uthread_create(&th2, t1_worker, (void *)(intptr_t)2);
    uthread_create(&th3, t1_worker, (void *)(intptr_t)3);

    uthread_run();
    uthread_shutdown();

    TEST_ASSERT(t1_log_idx == 6, "All iterations recorded");
    TEST_ASSERT(t1_log[0] == 1 && t1_log[1] == 2 && t1_log[2] == 3, "First round robin order");
    TEST_ASSERT(t1_log[3] == 1 && t1_log[4] == 2 && t1_log[5] == 3, "Second round robin order");
}

/* ========================================================================= */
/* Test 2: Mutex Mutual Exclusion & Trylock                                   */
/* ========================================================================= */
static uthread_mutex_t t2_mutex;
static volatile int t2_counter = 0;

static void *t2_worker(void *arg) {
    (void)arg;
    for (int i = 0; i < 100; i++) {
        uthread_mutex_lock(&t2_mutex);
        int temp = t2_counter;
        uthread_yield();
        t2_counter = temp + 1;
        uthread_mutex_unlock(&t2_mutex);
        uthread_yield();
    }
    return NULL;
}

static void test_mutex_exclusion(void) {
    uthread_init();
    uthread_mutex_init(&t2_mutex);
    t2_counter = 0;

    uthread_t ths[5];
    for (int i = 0; i < 5; i++) {
        uthread_create(&ths[i], t2_worker, NULL);
    }

    uthread_run();
    uthread_mutex_destroy(&t2_mutex);
    uthread_shutdown();

    TEST_ASSERT(t2_counter == 500, "Counter should be exactly 500 without races");
}

static void *t2_trylock_worker(void *arg) {
    (void)arg;
    uthread_mutex_lock(&t2_mutex);
    uthread_yield();
    uthread_mutex_unlock(&t2_mutex);
    return NULL;
}

static void *t2_trylock_checker(void *arg) {
    int *success_flag = (int *)arg;
    /* Trylock while another thread holds mutex */
    int rc = uthread_mutex_trylock(&t2_mutex);
    if (rc == -1) {
        *success_flag = 1;
    }
    return NULL;
}

static void test_mutex_trylock(void) {
    uthread_init();
    uthread_mutex_init(&t2_mutex);

    int trylock_blocked = 0;
    uthread_t th1, th2;
    uthread_create(&th1, t2_trylock_worker, NULL);
    uthread_create(&th2, t2_trylock_checker, &trylock_blocked);

    uthread_run();
    uthread_mutex_destroy(&t2_mutex);
    uthread_shutdown();

    TEST_ASSERT(trylock_blocked == 1, "Trylock should return -1 when mutex is locked");
}

/* ========================================================================= */
/* Test 3: Counting Semaphore                                                */
/* ========================================================================= */
static uthread_sem_t t3_sem;
static int t3_concurrent_count = 0;
static int t3_max_concurrency = 0;

static void *t3_worker(void *arg) {
    (void)arg;
    uthread_sem_wait(&t3_sem);
    t3_concurrent_count++;
    if (t3_concurrent_count > t3_max_concurrency) {
        t3_max_concurrency = t3_concurrent_count;
    }
    uthread_yield();
    t3_concurrent_count--;
    uthread_sem_post(&t3_sem);
    return NULL;
}

static void test_semaphore(void) {
    uthread_init();
    uthread_sem_init(&t3_sem, 2); /* Max 2 concurrent threads */
    t3_concurrent_count = 0;
    t3_max_concurrency = 0;

    uthread_t ths[6];
    for (int i = 0; i < 6; i++) {
        uthread_create(&ths[i], t3_worker, NULL);
    }

    uthread_run();
    uthread_sem_destroy(&t3_sem);
    uthread_shutdown();

    TEST_ASSERT(t3_max_concurrency <= 2, "Semaphore should never permit > 2 concurrent threads");
}

/* ========================================================================= */
/* Test 4: Condition Variable (Signal & Broadcast)                           */
/* ========================================================================= */
static uthread_mutex_t t4_mutex;
static uthread_cond_t  t4_cond;
static int t4_wake_count = 0;
static int t4_ready_flag = 0;

static void *t4_waiter(void *arg) {
    (void)arg;
    uthread_mutex_lock(&t4_mutex);
    while (!t4_ready_flag) {
        uthread_cond_wait(&t4_cond, &t4_mutex);
    }
    t4_wake_count++;
    uthread_mutex_unlock(&t4_mutex);
    return NULL;
}

static void *t4_signaler(void *arg) {
    (void)arg;
    uthread_yield();
    uthread_mutex_lock(&t4_mutex);
    t4_ready_flag = 1;
    uthread_cond_broadcast(&t4_cond);
    uthread_mutex_unlock(&t4_mutex);
    return NULL;
}

static void test_condvar_broadcast(void) {
    uthread_init();
    uthread_mutex_init(&t4_mutex);
    uthread_cond_init(&t4_cond);
    t4_wake_count = 0;
    t4_ready_flag = 0;

    uthread_t waiters[4];
    for (int i = 0; i < 4; i++) {
        uthread_create(&waiters[i], t4_waiter, NULL);
    }
    uthread_t sig;
    uthread_create(&sig, t4_signaler, NULL);

    uthread_run();

    uthread_mutex_destroy(&t4_mutex);
    uthread_cond_destroy(&t4_cond);
    uthread_shutdown();

    TEST_ASSERT(t4_wake_count == 4, "All 4 waiters should be woken by cond_broadcast");
}

/* ========================================================================= */
/* Test 5: Join & Return Values & Invalid Join Protection                    */
/* ========================================================================= */
static void *t5_worker(void *arg) {
    intptr_t val = (intptr_t)arg;
    uthread_yield();
    return (void *)(val * 10);
}

static void *t5_join_runner(void *arg) {
    (void)arg;
    uthread_t th;
    uthread_create(&th, t5_worker, (void *)(intptr_t)42);

    void *retval = NULL;
    int rc = uthread_join(th, &retval);
    TEST_ASSERT(rc == 0, "Join should succeed");
    TEST_ASSERT((intptr_t)retval == 420, "Join should receive computed retval 420");

    /* Second join on the same target should fail */
    int double_rc = uthread_join(th, &retval);
    TEST_ASSERT(double_rc == -1, "Double join on already joined thread should return -1");

    /* Self-join should fail */
    int self_rc = uthread_join(uthread_self(), &retval);
    TEST_ASSERT(self_rc == -1, "Joining self should return -1");

    return NULL;
}

static void test_join_and_errors(void) {
    uthread_init();
    uthread_t coordinator;
    uthread_create(&coordinator, t5_join_runner, NULL);
    uthread_run();
    uthread_shutdown();
}

/* ========================================================================= */
/* Test 6: Preemption with CPU-Bound Threads                                 */
/* ========================================================================= */
static volatile int t6_steps[2] = {0, 0};

static void *t6_cpu_worker(void *arg) {
    int id = (int)(intptr_t)arg;
    for (int i = 0; i < 50; i++) {
        t6_steps[id]++;
        /* Busy work without yielding */
        volatile unsigned long count = 0;
        while (count < 2000000UL) {
            count++;
        }
    }
    return NULL;
}

static void test_preemption(void) {
    uthread_init();
    t6_steps[0] = 0;
    t6_steps[1] = 0;

    uthread_enable_preemption(5000); /* 5ms quantum */

    uthread_t th1, th2;
    uthread_create(&th1, t6_cpu_worker, (void *)(intptr_t)0);
    uthread_create(&th2, t6_cpu_worker, (void *)(intptr_t)1);

    uthread_run();
    uthread_shutdown();

    TEST_ASSERT(t6_steps[0] == 50 && t6_steps[1] == 50,
                "Both CPU-bound threads should complete all steps via preemption");
}

/* ========================================================================= */
/* Test 7: Runtime Lifecycle (Init -> Run -> Shutdown Cycles)               */
/* ========================================================================= */
static void *t7_simple_worker(void *arg) {
    int *val = (int *)arg;
    (*val)++;
    return NULL;
}

static void test_lifecycle_repeat(void) {
    for (int cycle = 0; cycle < 3; cycle++) {
        uthread_init();
        int val = 0;
        uthread_t th;
        uthread_create(&th, t7_simple_worker, &val);
        uthread_run();
        uthread_shutdown();
        TEST_ASSERT(val == 1, "Repeated cycle should cleanly execute threads");
    }
}

/* ========================================================================= */
/* Main Test Runner                                                          */
/* ========================================================================= */
int main(void) {
    printf("=========================================\n");
    printf("Starting Mini Threading Kernel Test Suite\n");
    printf("=========================================\n");

    RUN_TEST(test_basic_cooperative);
    RUN_TEST(test_mutex_exclusion);
    RUN_TEST(test_mutex_trylock);
    RUN_TEST(test_semaphore);
    RUN_TEST(test_condvar_broadcast);
    RUN_TEST(test_join_and_errors);
    RUN_TEST(test_preemption);
    RUN_TEST(test_lifecycle_repeat);

    printf("=========================================\n");
    printf("Test Results: %d Passed, %d Failed\n", g_test_passed, g_test_failed);
    printf("=========================================\n");

    return g_test_failed > 0 ? 1 : 0;
}
