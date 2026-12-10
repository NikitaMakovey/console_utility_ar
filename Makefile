CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += -D_POSIX_C_SOURCE=200809L
TARGET  := myar

.PHONY: all test clean

all: $(TARGET)

$(TARGET): main.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ main.c

test: $(TARGET)
	./tests/run.sh ./$(TARGET)

clean:
	rm -f $(TARGET)
	rm -rf tests/tmp
