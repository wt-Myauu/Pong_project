# drivers/Makefile — 커널 모듈 빌드 (UTM 리눅스 VM 에서 크로스 컴파일)
#
# 사용법
#   make                                   # 아래 기본값으로 빌드
#   make KDIR=~/linux CROSS_COMPILE=aarch64-linux-gnu-
#                                          # 수업 때 쓰던 경로·컴파일러로 바꿔서 빌드
#   make clean
#
# 드라이버를 추가할 때는 obj-m 줄에 파일 이름(.o)만 덧붙인다.
#   예) obj-m += rotary.o button.o matrix.o

obj-m += rotary.o

# 공용 헤더 pong_dev.h 위치
ccflags-y += -I$(src)/../../include

# ---- 각자 VM 환경에 맞게 바꾸는 값 (명령줄에서 덮어쓰기 가능) ----
# KDIR          : 라즈베리 파이 커널 소스 경로
# ARCH          : 64비트 OS 면 arm64, 32비트 OS 면 arm
# CROSS_COMPILE : 64비트 OS 면 aarch64-linux-gnu-, 32비트 OS 면 arm-linux-gnueabihf-
KDIR ?= $(HOME)/linux
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean

.PHONY: all clean