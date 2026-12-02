# 응용 프로그램 빌드 (라즈베리 파이에서 make)
CC      ?= gcc
CFLAGS  += -Wall -Wextra -O2 -I../include
LDLIBS  += -pthread

SRCS = main.c game.c rank.c input.c display.c sound.c net.c
OBJS = $(SRCS:.c=.o)
TARGET = pong

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

%.o: %.c state.h game.h rank.h threads.h ../include/pong_dev.h
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean
