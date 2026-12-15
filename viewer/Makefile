# HDMI 뷰어 빌드
#
#   make                 노트북, 또는 데스크톱이 켜진 라즈베리 파이 (raylib 필요)
#   make PLATFORM=DRM    데스크톱 없이 콘솔로 부팅한 라즈베리 파이 (HDMI 전체 화면)
#   make pi              노트북에서 파이용 pong_bridge_pi 만들기 (크로스 컴파일, raylib 불필요)
#
# raylib 위치가 다르면: make RAYLIB_INC=... RAYLIB_LIB=...
# 오브젝트(.o)를 따로 만들지 않고 소스에서 바로 빌드한다.
# (노트북용과 파이용을 번갈아 빌드해도 서로 섞이지 않게)

PLATFORM   ?= DESKTOP
RAYLIB_INC ?= /usr/local/include
RAYLIB_LIB ?= /usr/local/lib
PI_CROSS   ?= aarch64-linux-gnu-

CC      = $(CROSS_COMPILE)gcc
CFLAGS  = -Wall -Wextra -O2 -std=gnu99 -I../app -I../include

ifeq ($(PLATFORM),DRM)
    VIEW_DEFS = -DVIEW_DRM=1
    RL_LIBS   = -L$(RAYLIB_LIB) -lraylib -lGLESv2 -lEGL -lgbm -ldrm -lpthread -lrt -lm -ldl -latomic
else
    VIEW_DEFS =
    RL_LIBS   = -L$(RAYLIB_LIB) -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
endif

APP = ../app
HDRS = render.h interp.h $(APP)/view_shm.h $(APP)/game.h $(APP)/rank.h ../include/pong_dev.h

VIEW_SRCS   = pong_view.c render.c interp.c $(APP)/view_shm.c $(APP)/rank.c
MOCK_SRCS   = mock.c $(APP)/view_shm.c $(APP)/game.c $(APP)/ai.c $(APP)/rank.c
BRIDGE_SRCS = bridge.c $(APP)/view_shm.c

all: hello_hdmi pong_view pong_mock pong_bridge

hello_hdmi: hello_hdmi.c
	$(CC) $(CFLAGS) -I$(RAYLIB_INC) -o $@ $< $(RL_LIBS)

pong_view: $(VIEW_SRCS) $(HDRS)
	$(CC) $(CFLAGS) $(VIEW_DEFS) -I$(RAYLIB_INC) -o $@ $(VIEW_SRCS) $(RL_LIBS)

# 가짜 게임과 전달 프로그램은 raylib 이 필요 없음
pong_mock: $(MOCK_SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(MOCK_SRCS) -lrt

pong_bridge: $(BRIDGE_SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(BRIDGE_SRCS) -lrt

# 파이용 전달 프로그램: 정적 링크라 파이에 복사해서 바로 실행 가능
pi: pong_bridge_pi

pong_bridge_pi: $(BRIDGE_SRCS) $(HDRS)
	$(PI_CROSS)gcc $(CFLAGS) -static -o $@ $(BRIDGE_SRCS) -lrt

clean:
	rm -f *.o hello_hdmi pong_view pong_mock pong_bridge pong_bridge_pi

.PHONY: all pi clean
