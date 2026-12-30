CC ?= gcc
CPPFLAGS := -Iinclude -D_POSIX_C_SOURCE=200809L
CFLAGS ?= -std=c11 -O2 -g
CFLAGS += -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes
LDFLAGS ?=
TARGET := jobrunner
SOURCES := src/main.c src/manager.c src/worker.c src/jobs.c src/protocol.c
OBJECTS := $(SOURCES:.c=.o)
.PHONY: all clean test
all: $(TARGET)
$(TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@
src/%.o: src/%.c include/jobrunner.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
test: $(TARGET)
	./tests/test_runner.sh
clean:
	rm -f $(OBJECTS) $(TARGET) results.txt test-results.txt
