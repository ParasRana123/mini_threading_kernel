#ifndef UTHREAD_SCHEDULER_H
#define UTHREAD_SCHEDULER_H

#include "tcb.h"

void scheduler_init(void);
void scheduler_run(void);    
                                    
void scheduler_cleanup(void);  

uthread_t scheduler_alloc_tid(void);
void      scheduler_register(tcb_t *t);   
tcb_t    *scheduler_find(uthread_t tid);
tcb_t    *scheduler_current(void);
int       scheduler_thread_count(void);

void scheduler_add_ready(tcb_t *t);
void scheduler_yield_to_next(tstate_t new_state_for_current);
void scheduler_enable_preemption(int quantum_usec);
void scheduler_disable_preemption(void);
void scheduler_disable_signal(void);
void scheduler_enable_signal(void);

#endif 