CC = $(CROSS_COMPILE)gcc
PWD = $(CURDIR)

# -static: PC 와 파이의 glibc 버전이 달라도 파이에서 실행되도록 정적 링크함
CFLAGS = -Wall -O2 -static

all: test_buzzer

test_buzzer: test_buzzer.c
	$(CC) $(CFLAGS) -o test_buzzer test_buzzer.c

clean:
	rm -f test_buzzer
