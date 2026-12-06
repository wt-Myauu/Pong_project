# tests/Makefile — 드라이버 단독 테스트 프로그램
#
# 사용법
#   VM 에서 크로스 컴파일 : make
#   라즈베리 파이에서 빌드 : make CROSS_COMPILE=
#
# 테스트를 추가할 때는 TESTS 줄에 이름만 덧붙인다.

CROSS_COMPILE ?= aarch64-linux-gnu-
CC     = $(CROSS_COMPILE)gcc
CFLAGS = -Wall -Wextra -O2 -I../include
# 수업 방식: 정적 링크 → 라즈베리 파이에 라이브러리 버전이 달라도 그대로 실행됨
LDFLAGS = -static

TESTS = test_rotary

all: $(TESTS)

%: %.c ../include/pong_dev.h
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(TESTS)

.PHONY: all clean