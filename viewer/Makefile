# HDMI 뷰어 빌드
#
#   make                 노트북, 또는 데스크톱이 켜진 라즈베리 파이 (창 모드)
#   make PLATFORM=DRM    데스크톱 없이 콘솔로 부팅한 라즈베리 파이 (HDMI 전체 화면)
#
# raylib 위치가 다르면: make RAYLIB_INC=... RAYLIB_LIB=...

PLATFORM   ?= DESKTOP
RAYLIB_INC ?= /usr/local/include
RAYLIB_LIB ?= /usr/local/lib

CC      ?= gcc
CFLAGS  += -Wall -Wextra -O2 -std=gnu99 -I../app -I../include -I$(RAYLIB_INC)

ifeq ($(PLATFORM),DRM)
    CFLAGS += -DVIEW_DRM=1
    RL_LIBS = -L$(RAYLIB_LIB) -lraylib -lGLESv2 -lEGL -lgbm -ldrm -lpthread -lrt -lm -ldl -latomic
else
    RL_LIBS = -L$(RAYLIB_LIB) -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
endif

APP = ../app
VIEW_OBJS = pong_view.o render.o interp.o $(APP)/view_shm.o $(APP)/rank.o
MOCK_OBJS = mock.o $(APP)/view_shm.o $(APP)/game.o $(APP)/rank.o
BRIDGE_OBJS = bridge.o $(APP)/view_shm.o
HDRS = render.h interp.h $(APP)/view_shm.h $(APP)/game.h $(APP)/rank.h ../include/pong_dev.h

all: hello_hdmi pong_view pong_mock pong_bridge

hello_hdmi: hello_hdmi.o
	$(CC) $(CFLAGS) -o $@ $^ $(RL_LIBS)

pong_view: $(VIEW_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(RL_LIBS)

# 가짜 게임과 전달 프로그램은 raylib 이 필요 없음
pong_mock: $(MOCK_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ -lrt

pong_bridge: $(BRIDGE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ -lrt

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f *.o $(APP)/view_shm.o hello_hdmi pong_view pong_mock pong_bridge

.PHONY: all clean
