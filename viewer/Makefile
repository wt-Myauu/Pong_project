# HDMI 뷰어 빌드
#
#   make                 노트북, 또는 데스크톱이 켜진 라즈베리 파이 (창 모드)
#   make PLATFORM=DRM    데스크톱 없이 콘솔로 부팅한 라즈베리 파이 (HDMI 전체 화면)
#
# VM 에서 크로스 컴파일 (app 처럼 CROSS_COMPILE 을 export 해 둔 상태)
#   make pong_mock pong_bridge                  raylib 이 필요 없어 바로 됨
#   make PLATFORM=DRM SYSROOT=~/pi-sysroot      hello_hdmi, pong_view 까지 전부
#     SYSROOT: 파이의 /usr/include, /usr/lib 를 복사해 둔 폴더 (파이용 raylib 도 그 안에 설치)
#
# raylib 위치가 다르면: make RAYLIB_INC=... RAYLIB_LIB=...

CC = $(CROSS_COMPILE)gcc
PWD = $(CURDIR)

PLATFORM   ?= DESKTOP
SYSROOT    ?=
RAYLIB_INC ?= $(SYSROOT)/usr/local/include
RAYLIB_LIB ?= $(SYSROOT)/usr/local/lib

CFLAGS = -Wall -Wextra -O2 -std=gnu99 -I../app -I../include

# -static: PC 와 파이의 glibc 버전이 달라도 파이에서 실행되도록 정적 링크함
# hello_hdmi, pong_view 는 GL·EGL 정적 라이브러리가 없어서 정적 링크가 안 됨
#   → 크로스 컴파일 때는 SYSROOT(파이의 라이브러리)에 맞춰 링크함
STATIC = -static

ifneq ($(SYSROOT),)
    RL_FLAGS = --sysroot=$(SYSROOT)
endif
RL_FLAGS += -I$(RAYLIB_INC)

ifeq ($(PLATFORM),DRM)
    CFLAGS += -DVIEW_DRM=1
    RL_LIBS = -L$(RAYLIB_LIB) -lraylib -lGLESv2 -lEGL -lgbm -ldrm -lpthread -lrt -lm -ldl -latomic
else
    RL_LIBS = -L$(RAYLIB_LIB) -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
endif

APP = ../app
VIEW_SRCS   = pong_view.c render.c interp.c $(APP)/view_shm.c $(APP)/rank.c
MOCK_SRCS   = mock.c $(APP)/view_shm.c $(APP)/game.c $(APP)/ai.c $(APP)/rank.c
BRIDGE_SRCS = bridge.c $(APP)/view_shm.c
HDRS = render.h interp.h $(APP)/view_shm.h $(APP)/game.h $(APP)/rank.h ../include/pong_dev.h

all: hello_hdmi pong_view pong_mock pong_bridge

hello_hdmi: hello_hdmi.c
	$(CC) $(CFLAGS) $(RL_FLAGS) -o hello_hdmi hello_hdmi.c $(RL_LIBS)

pong_view: $(VIEW_SRCS) $(HDRS)
	$(CC) $(CFLAGS) $(RL_FLAGS) -o pong_view $(VIEW_SRCS) $(RL_LIBS)

# 가짜 게임과 전달 프로그램은 raylib 이 필요 없음
pong_mock: $(MOCK_SRCS) $(HDRS)
	$(CC) $(CFLAGS) $(STATIC) -o pong_mock $(MOCK_SRCS) -lrt

pong_bridge: $(BRIDGE_SRCS) $(HDRS)
	$(CC) $(CFLAGS) $(STATIC) -o pong_bridge $(BRIDGE_SRCS) -lrt

clean:
	rm -f *.o hello_hdmi pong_view pong_mock pong_bridge

.PHONY: all clean
