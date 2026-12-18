#include "uthread.h"
#include "queue.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>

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

static long long elapsed_ms_since(const struct timespec *start) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (now.tv_sec - start->tv_sec) * 1000LL +
           (now.tv_nsec - start->tv_nsec) / 1000000LL;
}

/* ========================================================================= */
/* SECTION 1: THREAD SCHEDULING TESTS                                        */
/* ========================================================================= */

/* ------------------------------------------------------------------------- */
/* 1.1 Cooperative Round-Robin Ordering & uthread_self() Identity            */
/* ------------------------------------------------------------------------- */
static int s1_log[9];
static int s1_log_idx = 0;
static uthread_t s1_expected_tids[3];

static void *s1_worker(void *arg) {
    int idx = (int)(intptr_t)arg;
    TEST_ASSERT(uthread_self() == s1_expected_tids[idx],
                "uthread_self() must match assigned TID");

    int steps = (idx == 0) ? 2 : (idx == 1 ? 3 : 4);
    for (int i = 0; i < steps; i++) {
        s1_log[s1_log_idx++] = idx + 1;
        uthread_yield();
    }
    return NULL;
}

static void test_sched_cooperative_round_robin(void) {
    uthread_init();
    s1_log_idx = 0;

    for (int i = 0; i < 3; i++) {
        int rc = uthread_create(&s1_expected_tids[i], s1_worker, (void *)(intptr_t)i);
        TEST_ASSERT(rc == 0, "uthread_create should succeed");
    }

    uthread_run();
    uthread_shutdown();

    /* Expected FIFO round-robin with uneven step counts (2, 3, 4):
     * Round 1: 1, 2, 3
     * Round 2: 1, 2, 3 (thread 1 exits after yield)
     * Round 3: 2, 3    (thread 2 exits after yield)
     * Round 4: 3
     */
    const int expected[9] = {1, 2, 3, 1, 2, 3, 2, 3, 3};
    TEST_ASSERT(s1_log_idx == 9, "All 9 scheduling steps recorded");
    for (int i = 0; i < 9; i++) {
        TEST_ASSERT(s1_log[i] == expected[i], "Strict FIFO round-robin order");
    }
}

/* ------------------------------------------------------------------------- */
/* 1.2 Dynamic Thread Spawning & Explicit uthread_exit() vs Return           */
/* ------------------------------------------------------------------------- */
static void *s2_explicit_exit_child(void *arg) {
    intptr_t v = (intptr_t)arg;
    uthread_yield();
    uthread_exit((void *)(v + 100));
    return NULL; /* Unreachable */
}

static void *s2_implicit_return_child(void *arg) {
    intptr_t v = (intptr_t)arg;
    uthread_yield();
    return (void *)(v * 3);
}

static void *s2_parent_spawner(void *arg) {
    (void)arg;
    uthread_t c1, c2;
    TEST_ASSERT(uthread_create(&c1, s2_explicit_exit_child, (void *)(intptr_t)25) == 0,
                "Dynamic spawn child 1");
    TEST_ASSERT(uthread_create(&c2, s2_implicit_return_child, (void *)(intptr_t)17) == 0,
                "Dynamic spawn child 2");

    void *r1 = NULL;
    void *r2 = NULL;
    TEST_ASSERT(uthread_join(c1, &r1) == 0, "Join dynamically spawned child 1");
    TEST_ASSERT(uthread_join(c2, &r2) == 0, "Join dynamically spawned child 2");
    TEST_ASSERT((intptr_t)r1 == 125, "uthread_exit() delivers return value 125");
    TEST_ASSERT((intptr_t)r2 == 51, "Implicit return delivers return value 51");
    return (void *)(intptr_t)1;
}

static void test_sched_dynamic_spawn_and_exit(void) {
    uthread_init();
    uthread_t parent;
    uthread_create(&parent, s2_parent_spawner, NULL);
    uthread_run();
    uthread_shutdown();

    /* Invalid create guard */
    uthread_init();
    TEST_ASSERT(uthread_create(NULL, NULL, NULL) == -1,
                "uthread_create with NULL function must fail");
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 1.3 Preemptive Round-Robin Interleaving (SIGALRM / setitimer)             */
/* ------------------------------------------------------------------------- */
static volatile int s3_last_id = 0;
static volatile int s3_switches = 0;
static volatile unsigned long s3_iters[2] = {0, 0};
static struct timespec s3_start_time;

static void *s3_cpu_bound(void *arg) {
    int id = (int)(intptr_t)arg; /* 1 or 2 */
    while (s3_switches < 8 && elapsed_ms_since(&s3_start_time) < 2000) {
        if (s3_last_id != id) {
            s3_last_id = id;
            s3_switches++;
        }
        s3_iters[id - 1]++;
        for (volatile int k = 0; k < 50000; k++) {
        }
    }
    return NULL;
}

static void test_sched_preemptive_interleaving(void) {
    uthread_init();
    s3_last_id = 0;
    s3_switches = 0;
    s3_iters[0] = 0;
    s3_iters[1] = 0;
    clock_gettime(CLOCK_MONOTONIC, &s3_start_time);

    uthread_enable_preemption(2000); /* 2ms quantum */

    uthread_t t1, t2;
    uthread_create(&t1, s3_cpu_bound, (void *)(intptr_t)1);
    uthread_create(&t2, s3_cpu_bound, (void *)(intptr_t)2);

    uthread_run();
    uthread_disable_preemption();
    uthread_shutdown();

    TEST_ASSERT(s3_iters[0] > 0 && s3_iters[1] > 0,
                "Both CPU-bound threads must execute without voluntary yields");
    TEST_ASSERT(s3_switches >= 8,
                "SIGALRM preemption must interleave CPU-bound threads multiple times");
}

/* ------------------------------------------------------------------------- */
/* 1.4 High-Concurrency Scheduling (256 Threads)                             */
/* ------------------------------------------------------------------------- */
#define HIGH_CONC_COUNT 256
static int s4_completed[HIGH_CONC_COUNT];

static void *s4_worker(void *arg) {
    int idx = (int)(intptr_t)arg;
    uthread_yield();
    s4_completed[idx] = 1;
    return (void *)(intptr_t)(idx * 3 + 7);
}

static void *s4_coordinator(void *arg) {
    (void)arg;
    uthread_t tids[HIGH_CONC_COUNT];
    for (int i = 0; i < HIGH_CONC_COUNT; i++) {
        s4_completed[i] = 0;
        int rc = uthread_create(&tids[i], s4_worker, (void *)(intptr_t)i);
        TEST_ASSERT(rc == 0, "Create thread in 256-thread batch");
    }

    for (int i = 0; i < HIGH_CONC_COUNT; i++) {
        void *ret = NULL;
        int rc = uthread_join(tids[i], &ret);
        TEST_ASSERT(rc == 0, "Join thread in 256-thread batch");
        TEST_ASSERT((intptr_t)ret == (intptr_t)(i * 3 + 7),
                    "Correct return value from high-concurrency thread");
        TEST_ASSERT(s4_completed[i] == 1, "Thread marked completed");
    }
    return NULL;
}

static void test_sched_high_concurrency(void) {
    uthread_init();
    uthread_t coord;
    uthread_create(&coord, s4_coordinator, NULL);
    uthread_run();
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 1.5 Intrusive FIFO Queue Unit Invariants                                  */
/* ------------------------------------------------------------------------- */
static void test_sched_queue_invariants(void) {
    tqueue_t q;
    queue_init(&q);
    TEST_ASSERT(queue_empty(&q) == 1 && q.count == 0, "Initialized queue is empty");
    TEST_ASSERT(queue_pop(&q) == NULL, "Popping empty queue returns NULL");

    tcb_t *a = tcb_create(1, NULL, NULL, 4096);
    tcb_t *b = tcb_create(2, NULL, NULL, 4096);
    tcb_t *c = tcb_create(3, NULL, NULL, 4096);

    queue_push(&q, a);
    queue_push(&q, b);
    queue_push(&q, c);
    TEST_ASSERT(q.count == 3 && !queue_empty(&q), "Queue holds 3 items");

    /* Remove middle element */
    queue_remove(&q, b);
    TEST_ASSERT(q.count == 2, "Count decrements after middle remove");
    TEST_ASSERT(queue_pop(&q) == a, "First remaining item is a");
    TEST_ASSERT(queue_pop(&q) == c, "Second remaining item is c");
    TEST_ASSERT(queue_empty(&q) && q.head == NULL && q.tail == NULL,
                "Queue pointers reset cleanly when drained");

    /* Remove head and tail edge cases */
    queue_push(&q, a);
    queue_push(&q, b);
    queue_remove(&q, b); /* remove tail */
    TEST_ASSERT(q.tail == a && q.head == a && q.count == 1, "Tail pointer updated");
    queue_remove(&q, a); /* remove sole head/tail */
    TEST_ASSERT(queue_empty(&q) && q.count == 0, "Queue empty after sole removal");

    tcb_destroy(a);
    tcb_destroy(b);
    tcb_destroy(c);
}

/* ========================================================================= */
/* SECTION 2: SYNCHRONIZATION PRIMITIVES TESTS                               */
/* ========================================================================= */

/* ------------------------------------------------------------------------- */
/* 2.1 Mutex Mutual Exclusion & FIFO Wakeup Order                            */
/* ------------------------------------------------------------------------- */
static uthread_mutex_t m1_lock;
static volatile int m1_counter = 0;
static int m1_acq_order[4];
static int m1_acq_idx = 0;

static void *m1_contender(void *arg) {
    (void)arg;
    for (int i = 0; i < 100; i++) {
        uthread_mutex_lock(&m1_lock);
        int tmp = m1_counter;
        uthread_yield();
        m1_counter = tmp + 1;
        uthread_mutex_unlock(&m1_lock);
        uthread_yield();
    }
    return NULL;
}

static void *m1_fifo_holder(void *arg) {
    (void)arg;
    uthread_mutex_lock(&m1_lock);
    /* Yield twice so waiters 1, 2, 3 queue up in order */
    uthread_yield();
    uthread_yield();
    uthread_mutex_unlock(&m1_lock);
    return NULL;
}

static void *m1_fifo_waiter(void *arg) {
    int id = (int)(intptr_t)arg;
    uthread_mutex_lock(&m1_lock);
    m1_acq_order[m1_acq_idx++] = id;
    uthread_mutex_unlock(&m1_lock);
    return NULL;
}

static void test_sync_mutex_exclusion_and_fifo(void) {
    uthread_init();
    uthread_mutex_init(&m1_lock);
    m1_counter = 0;

    uthread_t ths[8];
    for (int i = 0; i < 8; i++) {
        uthread_create(&ths[i], m1_contender, NULL);
    }
    uthread_run();
    TEST_ASSERT(m1_counter == 800, "8 threads x 100 increments must equal 800");
    TEST_ASSERT(uthread_mutex_destroy(&m1_lock) == 0, "Destroy unlocked mutex succeeds");
    uthread_shutdown();

    /* FIFO waiter wakeup test */
    uthread_init();
    uthread_mutex_init(&m1_lock);
    m1_acq_idx = 0;

    uthread_t holder, w1, w2, w3;
    uthread_create(&holder, m1_fifo_holder, NULL);
    uthread_create(&w1, m1_fifo_waiter, (void *)(intptr_t)1);
    uthread_create(&w2, m1_fifo_waiter, (void *)(intptr_t)2);
    uthread_create(&w3, m1_fifo_waiter, (void *)(intptr_t)3);
    uthread_run();
    uthread_mutex_destroy(&m1_lock);
    uthread_shutdown();

    TEST_ASSERT(m1_acq_idx == 3, "All 3 FIFO waiters acquired lock");
    TEST_ASSERT(m1_acq_order[0] == 1 && m1_acq_order[1] == 2 && m1_acq_order[2] == 3,
                "Blocked mutex waiters wake in FIFO order");
}

/* ------------------------------------------------------------------------- */
/* 2.2 Mutex Trylock, Destroy & Error Handling                               */
/* ------------------------------------------------------------------------- */
static uthread_mutex_t m2_lock;
static int m2_trylock_failed = 0;
static int m2_destroy_busy_failed = 0;

static void *m2_holder(void *arg) {
    (void)arg;
    TEST_ASSERT(uthread_mutex_trylock(&m2_lock) == 0, "Trylock succeeds on free mutex");
    if (uthread_mutex_destroy(&m2_lock) == -1) {
        m2_destroy_busy_failed = 1;
    }
    uthread_yield();
    TEST_ASSERT(uthread_mutex_unlock(&m2_lock) == 0, "Unlock succeeds");
    return NULL;
}

static void *m2_prober(void *arg) {
    (void)arg;
    if (uthread_mutex_trylock(&m2_lock) == -1) {
        m2_trylock_failed = 1;
    }
    return NULL;
}

static void test_sync_mutex_trylock_and_errors(void) {
    TEST_ASSERT(uthread_mutex_init(NULL) == -1, "NULL mutex init fails");
    TEST_ASSERT(uthread_mutex_lock(NULL) == -1, "NULL mutex lock fails");
    TEST_ASSERT(uthread_mutex_trylock(NULL) == -1, "NULL mutex trylock fails");
    TEST_ASSERT(uthread_mutex_unlock(NULL) == -1, "NULL mutex unlock fails");
    TEST_ASSERT(uthread_mutex_destroy(NULL) == -1, "NULL mutex destroy fails");

    uthread_init();
    uthread_mutex_init(&m2_lock);
    TEST_ASSERT(uthread_mutex_unlock(&m2_lock) == -1, "Unlocking free mutex returns -1");

    m2_trylock_failed = 0;
    m2_destroy_busy_failed = 0;

    uthread_t h, p;
    uthread_create(&h, m2_holder, NULL);
    uthread_create(&p, m2_prober, NULL);
    uthread_run();

    TEST_ASSERT(m2_trylock_failed == 1, "Trylock returns -1 while held by another thread");
    TEST_ASSERT(m2_destroy_busy_failed == 1, "Destroy returns -1 while mutex is locked");
    TEST_ASSERT(uthread_mutex_destroy(&m2_lock) == 0, "Destroy succeeds after unlock");
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 2.3 Counting Semaphore Pool & Binary Rendezvous                           */
/* ------------------------------------------------------------------------- */
static uthread_sem_t sem_pool;
static uthread_sem_t sem_rend;
static int sem_active = 0;
static int sem_max_active = 0;
static int sem_entries = 0;
static int sem_rend_order[2];
static int sem_rend_idx = 0;

static void *sem_pool_worker(void *arg) {
    (void)arg;
    for (int i = 0; i < 3; i++) {
        uthread_sem_wait(&sem_pool);
        sem_active++;
        sem_entries++;
        if (sem_active > sem_max_active) {
            sem_max_active = sem_active;
        }
        uthread_yield();
        sem_active--;
        uthread_sem_post(&sem_pool);
    }
    return NULL;
}

static void *sem_rend_waiter(void *arg) {
    (void)arg;
    uthread_sem_wait(&sem_rend);
    sem_rend_order[sem_rend_idx++] = 2;
    return NULL;
}

static void *sem_rend_poster(void *arg) {
    (void)arg;
    uthread_yield();
    sem_rend_order[sem_rend_idx++] = 1;
    uthread_sem_post(&sem_rend);
    return NULL;
}

static void test_sync_semaphore_pool_and_rendezvous(void) {
    TEST_ASSERT(uthread_sem_init(NULL, 1) == -1, "NULL sem init fails");
    uthread_sem_t bad_sem;
    TEST_ASSERT(uthread_sem_init(&bad_sem, -1) == -1, "Negative initial sem value fails");

    /* Counting resource pool (capacity 3, 10 workers x 3 rounds = 30 entries) */
    uthread_init();
    uthread_sem_init(&sem_pool, 3);
    sem_active = 0;
    sem_max_active = 0;
    sem_entries = 0;

    uthread_t workers[10];
    for (int i = 0; i < 10; i++) {
        uthread_create(&workers[i], sem_pool_worker, NULL);
    }
    uthread_run();

    TEST_ASSERT(sem_max_active <= 3 && sem_max_active >= 2,
                "Counting semaphore enforces max 3 concurrent threads");
    TEST_ASSERT(sem_entries == 30, "All 30 semaphore acquisitions completed");
    TEST_ASSERT(uthread_sem_destroy(&sem_pool) == 0, "Destroy clean semaphore succeeds");
    uthread_shutdown();

    /* Zero-initialized rendezvous semaphore */
    uthread_init();
    uthread_sem_init(&sem_rend, 0);
    sem_rend_idx = 0;

    uthread_t rw, rp;
    uthread_create(&rw, sem_rend_waiter, NULL);
    uthread_create(&rp, sem_rend_poster, NULL);
    uthread_run();

    TEST_ASSERT(sem_rend_idx == 2 && sem_rend_order[0] == 1 && sem_rend_order[1] == 2,
                "Zero-init semaphore enforces poster-before-waiter ordering");
    uthread_sem_destroy(&sem_rend);
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 2.4 Condition Variable (Signal vs Broadcast & Mesa Predicate Recheck)     */
/* ------------------------------------------------------------------------- */
static uthread_mutex_t cv_mutex;
static uthread_cond_t  cv_cond;
static int cv_tokens = 0;
static int cv_consumed = 0;
static int cv_broadcast_flag = 0;
static int cv_broadcast_woken = 0;

static void *cv_token_consumer(void *arg) {
    (void)arg;
    uthread_mutex_lock(&cv_mutex);
    while (cv_tokens == 0) {
        uthread_cond_wait(&cv_cond, &cv_mutex);
    }
    cv_tokens--;
    cv_consumed++;
    uthread_mutex_unlock(&cv_mutex);
    return NULL;
}

static void *cv_token_producer(void *arg) {
    (void)arg;
    for (int i = 0; i < 4; i++) {
        uthread_yield();
        uthread_mutex_lock(&cv_mutex);
        cv_tokens++;
        uthread_cond_signal(&cv_cond);
        uthread_mutex_unlock(&cv_mutex);
    }
    return NULL;
}

static void *cv_bcast_waiter(void *arg) {
    (void)arg;
    uthread_mutex_lock(&cv_mutex);
    while (!cv_broadcast_flag) {
        uthread_cond_wait(&cv_cond, &cv_mutex);
    }
    cv_broadcast_woken++;
    uthread_mutex_unlock(&cv_mutex);
    return NULL;
}

static void *cv_bcast_signaler(void *arg) {
    (void)arg;
    uthread_yield();
    uthread_mutex_lock(&cv_mutex);
    cv_broadcast_flag = 1;
    uthread_cond_broadcast(&cv_cond);
    uthread_mutex_unlock(&cv_mutex);
    return NULL;
}

static void test_sync_condvar_signal_and_broadcast(void) {
    TEST_ASSERT(uthread_cond_init(NULL) == -1, "NULL cond init fails");
    TEST_ASSERT(uthread_cond_signal(NULL) == -1, "NULL cond signal fails");
    TEST_ASSERT(uthread_cond_broadcast(NULL) == -1, "NULL cond broadcast fails");
    TEST_ASSERT(uthread_cond_destroy(NULL) == -1, "NULL cond destroy fails");

    /* Part A: cond_signal waking 1 waiter per token */
    uthread_init();
    uthread_mutex_init(&cv_mutex);
    uthread_cond_init(&cv_cond);
    cv_tokens = 0;
    cv_consumed = 0;

    uthread_t cons[4], prod;
    for (int i = 0; i < 4; i++) {
        uthread_create(&cons[i], cv_token_consumer, NULL);
    }
    uthread_create(&prod, cv_token_producer, NULL);
    uthread_run();

    TEST_ASSERT(cv_consumed == 4 && cv_tokens == 0,
                "cond_signal wakes consumers cleanly for all 4 tokens");
    TEST_ASSERT(uthread_cond_destroy(&cv_cond) == 0, "Destroy clean condvar");
    uthread_mutex_destroy(&cv_mutex);
    uthread_shutdown();

    /* Part B: cond_broadcast waking all 6 waiters */
    uthread_init();
    uthread_mutex_init(&cv_mutex);
    uthread_cond_init(&cv_cond);
    cv_broadcast_flag = 0;
    cv_broadcast_woken = 0;

    uthread_t bw[6], bs;
    for (int i = 0; i < 6; i++) {
        uthread_create(&bw[i], cv_bcast_waiter, NULL);
    }
    uthread_create(&bs, cv_bcast_signaler, NULL);
    uthread_run();

    TEST_ASSERT(cv_broadcast_woken == 6, "cond_broadcast wakes all 6 waiters");
    uthread_cond_destroy(&cv_cond);
    uthread_mutex_destroy(&cv_mutex);
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 2.5 Join Fast-Path (Zombie), Slow-Path (Blocked), & Error Cases           */
/* ------------------------------------------------------------------------- */
static void *j_fast_finisher(void *arg) {
    return arg;
}

static void *j_slow_finisher(void *arg) {
    uthread_yield();
    uthread_yield();
    uthread_yield();
    return arg;
}

static int j_first_rc = -99;
static void *j_first_ret = NULL;
static int j_second_rc = -99;

static void *j_first_joiner(void *arg) {
    uthread_t target = (uthread_t)(intptr_t)arg;
    j_first_rc = uthread_join(target, &j_first_ret);
    return NULL;
}

static void *j_second_joiner(void *arg) {
    uthread_t target = (uthread_t)(intptr_t)arg;
    j_second_rc = uthread_join(target, NULL);
    return NULL;
}

static void *j_coordinator(void *arg) {
    (void)arg;
    uthread_t fast_th, slow_th, j1, j2;
    uthread_create(&fast_th, j_fast_finisher, (void *)(intptr_t)777);

    /* Yield twice so fast_th finishes and sits in TS_ZOMBIE before we join it */
    uthread_yield();
    uthread_yield();

    void *r_fast = NULL;
    TEST_ASSERT(uthread_join(fast_th, &r_fast) == 0, "Join already-zombie thread");
    TEST_ASSERT((intptr_t)r_fast == 777, "Zombie retval preserved");
    TEST_ASSERT(uthread_join(fast_th, &r_fast) == -1, "Double join returns -1");

    /* Spawn slow_th, then first and second joiners while slow_th is still alive */
    j_first_rc = -99;
    j_first_ret = NULL;
    j_second_rc = -99;
    uthread_create(&slow_th, j_slow_finisher, (void *)(intptr_t)888);
    uthread_create(&j1, j_first_joiner, (void *)(intptr_t)slow_th);
    uthread_create(&j2, j_second_joiner, (void *)(intptr_t)slow_th);

    /* Yield until both joiners complete; wait by joining j1 and j2 */
    TEST_ASSERT(uthread_join(j1, NULL) == 0, "Join first joiner");
    TEST_ASSERT(uthread_join(j2, NULL) == 0, "Join second joiner");
    TEST_ASSERT(j_first_rc == 0, "Blocking slow-path join succeeds");
    TEST_ASSERT((intptr_t)j_first_ret == 888, "Slow-path retval preserved");
    TEST_ASSERT(j_second_rc == -1, "Second concurrent joiner on same target must return -1");

    /* Self join & invalid TID */
    TEST_ASSERT(uthread_join(uthread_self(), NULL) == -1, "Self-join returns -1");
    TEST_ASSERT(uthread_join(99999, NULL) == -1, "Non-existent TID join returns -1");
    return NULL;
}

static void test_sync_join_paths_and_errors(void) {
    uthread_init();
    uthread_t coord;
    uthread_create(&coord, j_coordinator, NULL);
    uthread_run();
    uthread_shutdown();
}

/* ========================================================================= */
/* SECTION 3: CONCURRENT EXECUTION SCENARIOS                                 */
/* ========================================================================= */

/* ------------------------------------------------------------------------- */
/* 3.1 Multi-Producer / Multi-Consumer Bounded Buffer                        */
/* ------------------------------------------------------------------------- */
#define BB_CAP 4
#define BB_PRODUCERS 3
#define BB_CONSUMERS 3
#define BB_ITEMS_PER_PROD 20

typedef struct {
    int items[BB_CAP];
    int count;
    int in;
    int out;
    long long produced_sum;
    long long consumed_sum;
    int consumed_count;
    uthread_mutex_t lock;
    uthread_cond_t not_full;
    uthread_cond_t not_empty;
} bb_state_t;

static bb_state_t g_bb;

static void *bb_producer(void *arg) {
    int pid = (int)(intptr_t)arg;
    for (int i = 0; i < BB_ITEMS_PER_PROD; i++) {
        int val = pid * 1000 + i + 1;
        uthread_mutex_lock(&g_bb.lock);
        while (g_bb.count == BB_CAP) {
            uthread_cond_wait(&g_bb.not_full, &g_bb.lock);
        }
        TEST_ASSERT(g_bb.count >= 0 && g_bb.count < BB_CAP,
                    "Bounded buffer never overflows capacity");
        g_bb.items[g_bb.in] = val;
        g_bb.in = (g_bb.in + 1) % BB_CAP;
        g_bb.count++;
        g_bb.produced_sum += val;
        uthread_cond_signal(&g_bb.not_empty);
        uthread_mutex_unlock(&g_bb.lock);
        if (i % 2 == 0) uthread_yield();
    }
    return NULL;
}

static void *bb_consumer(void *arg) {
    (void)arg;
    int per_consumer = (BB_PRODUCERS * BB_ITEMS_PER_PROD) / BB_CONSUMERS;
    for (int i = 0; i < per_consumer; i++) {
        uthread_mutex_lock(&g_bb.lock);
        while (g_bb.count == 0) {
            uthread_cond_wait(&g_bb.not_empty, &g_bb.lock);
        }
        TEST_ASSERT(g_bb.count > 0 && g_bb.count <= BB_CAP,
                    "Bounded buffer never underflows");
        int val = g_bb.items[g_bb.out];
        g_bb.out = (g_bb.out + 1) % BB_CAP;
        g_bb.count--;
        g_bb.consumed_sum += val;
        g_bb.consumed_count++;
        uthread_cond_signal(&g_bb.not_full);
        uthread_mutex_unlock(&g_bb.lock);
        if (i % 3 == 0) uthread_yield();
    }
    return NULL;
}

static void test_concurrent_bounded_buffer(void) {
    uthread_init();
    g_bb.count = 0;
    g_bb.in = 0;
    g_bb.out = 0;
    g_bb.produced_sum = 0;
    g_bb.consumed_sum = 0;
    g_bb.consumed_count = 0;
    uthread_mutex_init(&g_bb.lock);
    uthread_cond_init(&g_bb.not_full);
    uthread_cond_init(&g_bb.not_empty);

    uthread_t prods[BB_PRODUCERS];
    uthread_t cons[BB_CONSUMERS];
    for (int i = 0; i < BB_PRODUCERS; i++) {
        uthread_create(&prods[i], bb_producer, (void *)(intptr_t)(i + 1));
    }
    for (int i = 0; i < BB_CONSUMERS; i++) {
        uthread_create(&cons[i], bb_consumer, (void *)(intptr_t)(i + 1));
    }

    uthread_run();

    TEST_ASSERT(g_bb.count == 0, "Bounded buffer drained cleanly");
    TEST_ASSERT(g_bb.consumed_count == BB_PRODUCERS * BB_ITEMS_PER_PROD,
                "All 60 items consumed");
    TEST_ASSERT(g_bb.produced_sum == g_bb.consumed_sum,
                "Produced checksum exactly matches consumed checksum");

    uthread_cond_destroy(&g_bb.not_full);
    uthread_cond_destroy(&g_bb.not_empty);
    uthread_mutex_destroy(&g_bb.lock);
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 3.2 Reusable Multi-Phase N-Thread Barrier                                 */
/* ------------------------------------------------------------------------- */
#define BARRIER_THREADS 5
#define BARRIER_ROUNDS  4

typedef struct {
    int count;
    int target;
    int generation;
    uthread_mutex_t lock;
    uthread_cond_t cond;
} barrier_t;

static barrier_t g_barrier;
static int g_phase_progress[BARRIER_THREADS];

static void barrier_wait(barrier_t *b) {
    uthread_mutex_lock(&b->lock);
    int gen = b->generation;
    b->count++;
    if (b->count == b->target) {
        b->count = 0;
        b->generation++;
        uthread_cond_broadcast(&b->cond);
    } else {
        while (gen == b->generation) {
            uthread_cond_wait(&b->cond, &b->lock);
        }
    }
    uthread_mutex_unlock(&b->lock);
}

static void *barrier_worker(void *arg) {
    int id = (int)(intptr_t)arg;
    for (int r = 0; r < BARRIER_ROUNDS; r++) {
        /* Verify no peer is ahead by > 1 or behind past barrier */
        for (int p = 0; p < BARRIER_THREADS; p++) {
            TEST_ASSERT(g_phase_progress[p] == r,
                        "All threads must be in synchronized barrier phase");
        }
        uthread_yield();
        g_phase_progress[id] = r + 1;
        barrier_wait(&g_barrier);
    }
    return NULL;
}

static void test_concurrent_barrier_phases(void) {
    uthread_init();
    g_barrier.count = 0;
    g_barrier.target = BARRIER_THREADS;
    g_barrier.generation = 0;
    uthread_mutex_init(&g_barrier.lock);
    uthread_cond_init(&g_barrier.cond);

    uthread_t ths[BARRIER_THREADS];
    for (int i = 0; i < BARRIER_THREADS; i++) {
        g_phase_progress[i] = 0;
        uthread_create(&ths[i], barrier_worker, (void *)(intptr_t)i);
    }
    uthread_run();

    for (int i = 0; i < BARRIER_THREADS; i++) {
        TEST_ASSERT(g_phase_progress[i] == BARRIER_ROUNDS,
                    "Every thread completed all barrier rounds");
    }

    uthread_cond_destroy(&g_barrier.cond);
    uthread_mutex_destroy(&g_barrier.lock);
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 3.3 3-Stage Concurrent Pipeline (Generator -> Transformer -> Aggregator)  */
/* ------------------------------------------------------------------------- */
#define PIPE_ITEMS 24

typedef struct {
    int buf[8];
    int head, tail, count;
    uthread_mutex_t lock;
    uthread_cond_t not_full;
    uthread_cond_t not_empty;
} pipe_chan_t;

static pipe_chan_t pipe_c1, pipe_c2;
static long long pipe_final_sum = 0;
static int pipe_final_count = 0;

static void pipe_chan_init(pipe_chan_t *c) {
    c->head = c->tail = c->count = 0;
    uthread_mutex_init(&c->lock);
    uthread_cond_init(&c->not_full);
    uthread_cond_init(&c->not_empty);
}

static void pipe_chan_destroy(pipe_chan_t *c) {
    uthread_cond_destroy(&c->not_full);
    uthread_cond_destroy(&c->not_empty);
    uthread_mutex_destroy(&c->lock);
}

static void pipe_send(pipe_chan_t *c, int v) {
    uthread_mutex_lock(&c->lock);
    while (c->count == 8) {
        uthread_cond_wait(&c->not_full, &c->lock);
    }
    c->buf[c->tail] = v;
    c->tail = (c->tail + 1) % 8;
    c->count++;
    uthread_cond_signal(&c->not_empty);
    uthread_mutex_unlock(&c->lock);
}

static int pipe_recv(pipe_chan_t *c) {
    uthread_mutex_lock(&c->lock);
    while (c->count == 0) {
        uthread_cond_wait(&c->not_empty, &c->lock);
    }
    int v = c->buf[c->head];
    c->head = (c->head + 1) % 8;
    c->count--;
    uthread_cond_signal(&c->not_full);
    uthread_mutex_unlock(&c->lock);
    return v;
}

static void *pipe_stage1_gen(void *arg) {
    (void)arg;
    for (int i = 1; i <= PIPE_ITEMS; i++) {
        pipe_send(&pipe_c1, i);
        if (i % 4 == 0) uthread_yield();
    }
    return NULL;
}

static void *pipe_stage2_transform(void *arg) {
    (void)arg;
    for (int i = 0; i < PIPE_ITEMS; i++) {
        int x = pipe_recv(&pipe_c1);
        pipe_send(&pipe_c2, x * 2);
    }
    return NULL;
}

static void *pipe_stage3_agg(void *arg) {
    (void)arg;
    for (int i = 0; i < PIPE_ITEMS; i++) {
        int y = pipe_recv(&pipe_c2);
        pipe_final_sum += y;
        pipe_final_count++;
    }
    return NULL;
}

static void test_concurrent_pipeline(void) {
    uthread_init();
    pipe_chan_init(&pipe_c1);
    pipe_chan_init(&pipe_c2);
    pipe_final_sum = 0;
    pipe_final_count = 0;

    uthread_t s1, s2, s3;
    uthread_create(&s1, pipe_stage1_gen, NULL);
    uthread_create(&s2, pipe_stage2_transform, NULL);
    uthread_create(&s3, pipe_stage3_agg, NULL);
    uthread_run();

    /* Sum of 2*i for i=1..24 = 2 * (24*25/2) = 600 */
    TEST_ASSERT(pipe_final_count == PIPE_ITEMS, "All 24 items traversed 3-stage pipeline");
    TEST_ASSERT(pipe_final_sum == 600, "Pipeline output sum equals 600");

    pipe_chan_destroy(&pipe_c1);
    pipe_chan_destroy(&pipe_c2);
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 3.4 Preemption + Synchronization Mixed Stress Test (Signal Masking)       */
/* ------------------------------------------------------------------------- */
static uthread_mutex_t mix_mutex;
static uthread_mutex_t mix_metric_lock;
static uthread_sem_t   mix_sem;
static volatile int    mix_counter = 0;
static int             mix_sem_active = 0;
static int             mix_sem_max = 0;
static int             mix_sem_total = 0;
static volatile int    mix_stop_cpu = 0;

static void *mix_cpu_hog(void *arg) {
    (void)arg;
    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);
    while (!mix_stop_cpu && elapsed_ms_since(&start) < 200) {
        for (volatile int k = 0; k < 40000; k++) {
        }
    }
    return NULL;
}

static void *mix_mutex_worker(void *arg) {
    (void)arg;
    for (int i = 0; i < 200; i++) {
        uthread_mutex_lock(&mix_mutex);
        int tmp = mix_counter;
        for (volatile int k = 0; k < 2000; k++) {
        }
        mix_counter = tmp + 1;
        uthread_mutex_unlock(&mix_mutex);
    }
    return NULL;
}

static void *mix_sem_worker(void *arg) {
    (void)arg;
    for (int i = 0; i < 25; i++) {
        uthread_sem_wait(&mix_sem);
        uthread_mutex_lock(&mix_metric_lock);
        mix_sem_active++;
        if (mix_sem_active > mix_sem_max) {
            mix_sem_max = mix_sem_active;
        }
        mix_sem_total++;
        uthread_mutex_unlock(&mix_metric_lock);

        for (volatile int k = 0; k < 10000; k++) {
        }

        uthread_mutex_lock(&mix_metric_lock);
        mix_sem_active--;
        uthread_mutex_unlock(&mix_metric_lock);
        uthread_sem_post(&mix_sem);
    }
    return NULL;
}

static void *mix_supervisor(void *arg) {
    (void)arg;
    uthread_t m_ths[4], s_ths[4], c_ths[2];
    for (int i = 0; i < 2; i++) {
        uthread_create(&c_ths[i], mix_cpu_hog, NULL);
    }
    for (int i = 0; i < 4; i++) {
        uthread_create(&m_ths[i], mix_mutex_worker, NULL);
        uthread_create(&s_ths[i], mix_sem_worker, NULL);
    }

    for (int i = 0; i < 4; i++) {
        uthread_join(m_ths[i], NULL);
        uthread_join(s_ths[i], NULL);
    }
    mix_stop_cpu = 1;
    for (int i = 0; i < 2; i++) {
        uthread_join(c_ths[i], NULL);
    }
    return NULL;
}

static void test_concurrent_preemption_with_sync(void) {
    uthread_init();
    uthread_mutex_init(&mix_mutex);
    uthread_mutex_init(&mix_metric_lock);
    uthread_sem_init(&mix_sem, 2);

    mix_counter = 0;
    mix_sem_active = 0;
    mix_sem_max = 0;
    mix_sem_total = 0;
    mix_stop_cpu = 0;

    uthread_enable_preemption(2000); /* 2ms quantum */

    uthread_t sup;
    uthread_create(&sup, mix_supervisor, NULL);
    uthread_run();

    uthread_disable_preemption();
    TEST_ASSERT(mix_counter == 800,
                "Mutex counter remains race-free under active SIGALRM preemption");
    TEST_ASSERT(mix_sem_max <= 2,
                "Semaphore bound (<=2) preserved under active SIGALRM preemption");
    TEST_ASSERT(mix_sem_total == 100,
                "All 100 semaphore acquisitions completed under preemption");

    uthread_sem_destroy(&mix_sem);
    uthread_mutex_destroy(&mix_metric_lock);
    uthread_mutex_destroy(&mix_mutex);
    uthread_shutdown();
}

/* ------------------------------------------------------------------------- */
/* 3.5 Repeated Runtime Lifecycle (Init -> Run -> Shutdown Cycles)           */
/* ------------------------------------------------------------------------- */
static void *life_worker(void *arg) {
    int *val = (int *)arg;
    (*val)++;
    uthread_yield();
    return NULL;
}

static void test_lifecycle_repeat(void) {
    for (int cycle = 0; cycle < 5; cycle++) {
        uthread_init();
        int val = 0;
        uthread_t th1, th2;
        uthread_create(&th1, life_worker, &val);
        uthread_create(&th2, life_worker, &val);
        uthread_run();
        uthread_shutdown();
        TEST_ASSERT(val == 2, "Repeated init/run/shutdown cycle executes cleanly");
    }
}

/* ========================================================================= */
/* Main Test Runner                                                          */
/* ========================================================================= */
int main(void) {
    printf("============================================================\n");
    printf("  Mini Threading Kernel — Automated Test Suite (15 Suites)  \n");
    printf("============================================================\n\n");

    printf("[1] Thread Scheduling Tests\n");
    RUN_TEST(test_sched_cooperative_round_robin);
    RUN_TEST(test_sched_dynamic_spawn_and_exit);
    RUN_TEST(test_sched_preemptive_interleaving);
    RUN_TEST(test_sched_high_concurrency);
    RUN_TEST(test_sched_queue_invariants);

    printf("\n[2] Synchronization Primitives Tests\n");
    RUN_TEST(test_sync_mutex_exclusion_and_fifo);
    RUN_TEST(test_sync_mutex_trylock_and_errors);
    RUN_TEST(test_sync_semaphore_pool_and_rendezvous);
    RUN_TEST(test_sync_condvar_signal_and_broadcast);
    RUN_TEST(test_sync_join_paths_and_errors);

    printf("\n[3] Concurrent Execution Scenarios\n");
    RUN_TEST(test_concurrent_bounded_buffer);
    RUN_TEST(test_concurrent_barrier_phases);
    RUN_TEST(test_concurrent_pipeline);
    RUN_TEST(test_concurrent_preemption_with_sync);
    RUN_TEST(test_lifecycle_repeat);

    printf("\n============================================================\n");
    printf("  Test Results: %d Passed, %d Failed (Total: %d)\n",
           g_test_passed, g_test_failed, g_test_passed + g_test_failed);
    printf("============================================================\n");

    return g_test_failed > 0 ? 1 : 0;
}
