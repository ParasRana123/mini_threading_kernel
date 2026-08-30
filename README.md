# Microkernel-Style User-Level Threading Runtime

A cooperative **and** preemptive user-level (N:1) threading library for
Linux, written in C on top of POSIX `ucontext`. Threads are scheduled
entirely in user space by a round-robin scheduler — no kernel thread is
created per user thread, so context switches are just a `swapcontext()`
call instead of a syscall.

The codebase is deliberately split into small, single-responsibility
modules — TCB, queue, context, scheduler, sync — mirroring a
microkernel design: each layer only knows about the layer below it, and
the scheduler is the one piece of trusted "kernel" code every other
module goes through.

```
Tech stack : C, Linux, POSIX (ucontext, signal, setitimer)
Build      : GNU Make + gcc
```

---

## 1. Features

- **Thread lifecycle** — create, run, yield, exit, join (with return
  values), like a tiny `pthread` clone.
- **Round-robin scheduler** — separate ready queue and per-primitive
  blocked queues; O(1) enqueue/dequeue.
- **Cooperative scheduling** — `uthread_yield()` for voluntary context
  switches.
- **Preemptive scheduling** — optional `SIGALRM` + `setitimer` timer
  forcibly preempts a thread after its quantum expires, so CPU-bound
  threads that never yield still get interleaved.
- **Synchronization primitives** — mutex, counting semaphore, Mesa-style
  condition variable, and `uthread_join`.
- **No kernel thread overhead** — the whole runtime lives inside a
  single OS thread/process; switching threads never enters the kernel
  scheduler.

---

## 2. Project layout

```
uthreads/
├── Makefile
├── README.md
├── include/
│   ├── tcb.h         Thread Control Block + thread states
│   ├── queue.h        Intrusive FIFO queue (ready queue + wait queues)
│   ├── context.h      ucontext setup + entry trampoline
│   ├── scheduler.h     Round-robin core, preemption, "kernel" API
│   ├── sync.h          Mutex / semaphore / condition variable
│   └── uthread.h       Public API — the only header user code needs
├── src/
│   ├── tcb.c
│   ├── queue.c
│   ├── context.c
│   ├── scheduler.c
│   └── uthread.c
├── examples/
│   ├── ex1_basic.c              Cooperative round-robin
│   ├── ex2_producer_consumer.c  Mutex + condvar bounded buffer
│   ├── ex3_preemption.c         SIGALRM preemption + semaphore
│   └── ex4_join.c               uthread_join with return values
├── tests/
│   └── test_suite.c             Automated unit/integration tests
├── backend/
│   ├── server.py                Python HTTP & SSE API server
│   └── kernel_engine.py         Interactive kernel simulation engine
└── frontend/
    ├── index.html               Visualizer Dashboard UI
    ├── index.css                Modern cyber dark theme & styling
    └── app.js                   Live client state & Gantt charts
```

### Module responsibilities (the "microkernel" separation)

| Layer          | File(s)              | Responsibility                                                                 |
|----------------|-----------------------|---------------------------------------------------------------------------------|
| TCB            | `tcb.c/h`             | Allocates/frees a thread's control block + stack. Knows nothing about scheduling. |
| Queue          | `queue.c/h`           | Generic intrusive FIFO of TCBs. Used for the ready queue *and* every sync primitive's wait queue. |
| Context        | `context.c/h`         | Wraps `getcontext`/`makecontext`; installs the trampoline that invokes the user's thread function. |
| Scheduler      | `scheduler.c/h`       | The "kernel": owns the ready queue, the thread table, `swapcontext` calls, and the preemption timer/signal handler. |
| Sync           | `sync.c/h`             | Mutex / semaphore / condvar, built entirely on top of the scheduler's `scheduler_yield_to_next()` and `scheduler_add_ready()` — no primitive touches `ucontext` directly. |
| Public API     | `uthread.c/h`          | Thin façade (`uthread_create`, `uthread_join`, ...) that user programs actually call. |

---

## 3. How it works

### 3.1 Context switching model

There are three kinds of `ucontext_t` in play:

1. **`main_ctx`** — the real caller's context (your `main()`), saved once
   when `uthread_run()` is called.
2. **`sched_ctx`** — a dedicated scheduler context with its own stack,
   running `scheduler_loop()` forever.
3. **One `ucontext_t` per thread** — stored in each `tcb_t`.

Control flow is always **thread → scheduler → thread**, never
thread → thread directly:

```
main()
  └─ uthread_run()
        └─ swapcontext(&main_ctx, &sched_ctx)
              └─ scheduler_loop():
                    pop next ready TCB
                    swapcontext(&sched_ctx, &next->context)  ──▶ thread runs
                    ◀── thread calls uthread_yield()/blocks/exits,
                        which does swapcontext(&self->context, &sched_ctx)
                    loop again
              when no thread is runnable:
                    setcontext(&main_ctx)   ──▶ back to real main()
```

This means the scheduler loop itself is just another `ucontext_t`
executing on its own stack — it's not special-cased inside every
thread, which keeps the switching logic in exactly one place
(`scheduler_yield_to_next()`).

### 3.2 Thread states

```
TS_READY  ──(scheduled)──▶ TS_RUNNING ──(yield)──▶ TS_READY
                               │
                               ├─(blocks on mutex/sem/cond/join)─▶ TS_BLOCKED ──(woken)──▶ TS_READY
                               │
                               └─(returns / uthread_exit)──▶ TS_ZOMBIE ──(joined)──▶ TS_TERMINATED
```

- **TS_ZOMBIE** — the thread function has returned but nobody has
  called `uthread_join()` on it yet; its return value is kept alive in
  the TCB.
- **TS_TERMINATED** — either already joined, or created as
  non-joinable (not currently exposed via the public API, but the field
  exists for that extension).

### 3.3 Preemption

`uthread_enable_preemption(quantum_usec)` installs a `SIGALRM` handler
and arms `setitimer(ITIMER_REAL, ...)` to fire every `quantum_usec`
microseconds. The handler calls the same
`scheduler_yield_to_next(TS_READY)` a voluntary `uthread_yield()` would
call — from the thread's point of view, being preempted looks
identical to yielding.

Every synchronization primitive brackets its queue manipulation with
`scheduler_disable_signal()` / `scheduler_enable_signal()`
(`sigprocmask` around `SIGALRM`) so a timer interrupt can never land in
the middle of a mutex/semaphore/condvar's internal bookkeeping.

> **Known simplification:** calling `swapcontext()` from inside a
> signal handler is not strictly POSIX async-signal-safe. This is the
> same approach used by most teaching-oriented user-level threading
> libraries (e.g. course projects modeled on xv6/OSTEP-style green
> threads) and works reliably in practice on Linux/glibc, but a
> production-grade implementation would instead set a flag in the
> handler and perform the actual switch at a safe checkpoint.

---

## 4. Building

Requirements: `gcc`, GNU `make`, glibc with `ucontext.h` (standard on
any Linux distro).

```bash
cd uthreads
make examples      # builds libuthread.a + all 4 example binaries
```

Other targets:

```bash
make            # just build libuthread.a
make clean      # remove build artifacts and binaries
```

## 5. Running

```bash
./ex1_basic              # cooperative round-robin (explicit uthread_yield)
./ex2_producer_consumer  # mutex + condvar bounded buffer
./ex3_preemption         # SIGALRM-driven preemption + semaphore
./ex4_join               # uthread_join collecting a return value
```

### Using the library in your own program

```bash
gcc -Wall -Iinclude your_program.c -L. -luthread -o your_program
```

```c
#include "uthread.h"
#include <stdio.h>

void *worker(void *arg) {
    long id = (long)arg;
    for (int i = 0; i < 3; i++) {
        printf("thread %ld: step %d\n", id, i);
        uthread_yield();
    }
    return NULL;
}

int main(void) {
    uthread_init();

    uthread_t t1, t2;
    uthread_create(&t1, worker, (void *)1);
    uthread_create(&t2, worker, (void *)2);

    uthread_run();       // drives the scheduler until every thread finishes
    uthread_shutdown();  // frees TCBs, stacks, scheduler stack
    return 0;
}
```

---

## 6. Public API reference (`include/uthread.h`)

| Function | Description |
|---|---|
| `int uthread_init(void)` | One-time runtime init. Safe to call more than once. |
| `int uthread_create(uthread_t *tid, uthread_func_t func, void *arg)` | Creates a thread, places it on the ready queue. Doesn't run until `uthread_run()`. |
| `void uthread_yield(void)` | Voluntarily give up the CPU. |
| `void uthread_exit(void *retval)` | Terminate the calling thread; wakes any joiner. Never returns. |
| `int uthread_join(uthread_t tid, void **retval)` | Block until `tid` finishes; retrieve its return value. |
| `uthread_t uthread_self(void)` | Returns the calling thread's id. |
| `void uthread_enable_preemption(int quantum_usec)` | Turn on timer-based preemption with the given slice length. |
| `void uthread_disable_preemption(void)` | Turn preemption off. |
| `int uthread_run(void)` | Enter the scheduler loop; returns once every thread has finished (or deadlocked). |
| `void uthread_shutdown(void)` | Free all runtime resources. Call after `uthread_run()`. |

### Synchronization (`include/sync.h`)

| Type | Functions |
|---|---|
| `uthread_mutex_t` | `uthread_mutex_init/lock/trylock/unlock/destroy` |
| `uthread_sem_t` | `uthread_sem_init/wait/post/destroy` |
| `uthread_cond_t` | `uthread_cond_init/wait/signal/broadcast/destroy` (Mesa semantics — same usage pattern as `pthread_cond_t`: always re-check your predicate in a `while` loop after `uthread_cond_wait`) |

---

## 7. Design notes / trade-offs

- **N:1 model** — all user threads multiplex onto a single OS
  thread/process. This means no real parallelism across CPU cores (by
  design — the point of the project is demonstrating scheduling and
  synchronization mechanics, not SMP throughput), and a blocking
  syscall in one uthread stalls the whole runtime.
- **Fixed-size thread table** (`MAX_THREADS = 1024` in `scheduler.c`) —
  simple array instead of a dynamic structure, trading a hard cap for
  O(1) `uthread_join()` lookups by tid. Easy to swap for a hash map if
  needed.
- **Non-recursive mutex** — a thread that locks a mutex it already
  holds will deadlock, same as `PTHREAD_MUTEX_NORMAL`.
- **Deadlock detection is best-effort** — if the ready queue is empty
  but threads remain blocked, the scheduler prints a diagnostic and
  returns to `main()` rather than hanging forever.
- **Stack size** — each thread gets a 256 KB stack by default
  (`UTHREAD_DEFAULT_STACK_SIZE` in `tcb.h`); the scheduler's own stack
  is likewise 256 KB. Adjust for deeply recursive workloads.

---

## 8. Interactive Web Dashboard & Visualizer

A web-based dashboard and scheduling debugger is included to visualize thread lifecycles, intrusive FIFO queues, context switches, synchronization wait queues, and preemption ticks in real time.

### Starting the Visualizer

```bash
python backend/server.py
```

Then open `http://localhost:8080` in your web browser.

### Key Visualizer Features

- **TCB Inspector**: Real-time thread control blocks with state badges (`READY`, `RUNNING`, `BLOCKED`, `ZOMBIE`, `TERMINATED`).
- **Intrusive FIFO Queues**: Animated Ready Queue, Mutex Wait Queue, and Condition Variable Wait Queues.
- **CPU & Context Switch Core**: Shows active thread execution, `sched_ctx` swaps, and preemption timer countdown.
- **Gantt Timeline**: Visual trace of thread execution bursts and interleaving.
- **Real-Time Terminal**: Streams live execution logs directly from compiled Linux C binaries via Server-Sent Events (SSE).
- **Custom Thread Lab**: Interactively build custom thread workloads, adjust quantum slices, and step through scheduling decisions.