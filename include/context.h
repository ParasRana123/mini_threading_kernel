#ifndef UTHREAD_CONTEXT_H
#define UTHREAD_CONTEXT_H

#include "tcb.h"
void context_init(tcb_t *t, void (*entry)(void));

#endif