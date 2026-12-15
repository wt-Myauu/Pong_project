CC = $(CROSS_COMPILE)gcc
PWD = $(CURDIR)

# -static: PC 와 파이의 glibc 버전이 달라도 파이에서 실행되도록 정적 링크함
CFLAGS = -Wall -Wextra -O2 -static -I../include
LDLIBS = -pthread


SRCS = main.c game.c ai.c rank.c view.c input.c output.c ai_thread.c

HDRS = game.h rank.h shared.h ../include/pong_dev.h

all: pong

pong: $(SRCS) $(HDRS)
  $(CC) $(CFLAGS) -o pong $(SRCS) $(LDLIBS)

clean:
	rm -f pong *.o

.PHONY: all clean
