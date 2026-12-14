# 응용 프로그램 빌드 (라즈베리 파이에서 make)
CC      ?= gcc
CFLAGS  += -Wall -Wextra -O2 -I../include
LDLIBS  += -pthread -lrt

SRCS = main.c game.c rank.c view.c input.c output.c view_shm.c
OBJS = $(SRCS:.c=.o)
HDRS = game.h rank.h shared.h view_shm.h ../include/pong_dev.h
TARGET = pong

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean
