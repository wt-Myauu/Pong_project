# drivers/rotary/test/Makefile — 로터리 드라이버 단독 테스트 프로그램
#
# 사용법 (VM 에서 크로스 컴파일)
#   make                    # → test_rotary
#   make clean

CROSS_COMPILE ?= aarch64-linux-gnu-
CC = $(CROSS_COMPILE)gcc

# -I: 공용 헤더 pong_dev.h 위치
# -static: PC 와 파이의 glibc 버전이 달라도 파이에서 실행되도록 정적 링크함
CFLAGS = -Wall -O2 -static -I../../../include

all: test_rotary

test_rotary: test_rotary.c ../../../include/pong_dev.h
	$(CC) $(CFLAGS) -o test_rotary test_rotary.c

clean:
	rm -f test_rotary

.PHONY: all clean
