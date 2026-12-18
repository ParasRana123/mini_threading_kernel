CC      = gcc
CFLAGS  = -Wall -Wextra -Werror -pedantic -Iinclude -D_GNU_SOURCE -O2 -g
AR      = ar
ARFLAGS = rcs

SRCS    = src/tcb.c src/queue.c src/context.c src/scheduler.c src/sync.c src/uthread.c
OBJS    = $(SRCS:.c=.o)
LIB     = libuthread.a

EXAMPLES = ex1_basic ex2_producer_consumer ex3_preemption ex4_join
TEST_BIN = test_runner

.PHONY: all lib examples test test-py test-all clean

all: lib examples

lib: $(LIB)

$(LIB): $(OBJS)
	$(AR) $(ARFLAGS) $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

examples: $(EXAMPLES)

ex1_basic: examples/ex1_basic.c $(LIB)
	$(CC) $(CFLAGS) $< -L. -luthread -o $@

ex2_producer_consumer: examples/ex2_producer_consumer.c $(LIB)
	$(CC) $(CFLAGS) $< -L. -luthread -o $@

ex3_preemption: examples/ex3_preemption.c $(LIB)
	$(CC) $(CFLAGS) $< -L. -luthread -o $@

ex4_join: examples/ex4_join.c $(LIB)
	$(CC) $(CFLAGS) $< -L. -luthread -o $@

test: $(TEST_BIN)
	./$(TEST_BIN)

test-py:
	python3 -m unittest tests/test_simulation_and_server.py -v

test-all: test test-py

$(TEST_BIN): tests/test_suite.c $(LIB)
	$(CC) $(CFLAGS) $< -L. -luthread -o $@

clean:
	rm -f $(OBJS) $(LIB) $(EXAMPLES) $(TEST_BIN) tests/*.o
