/*
 * pong_view.c — HDMI 뷰어의 시작점(main): 게임 상태를 읽어서 1초에 60번 그린다
 *
 * [전체 그림]
 *   게임(app/pong)          : 공과 패들을 움직이고 점수를 판정한다. 매 순간의 상태를
 *                            "공유 메모리"라는 칠판에 적어 둔다.
 *   뷰어(viewer/pong_view)  : 그 칠판을 1초에 60번 들여다보고 모니터에 그린다. (이 파일)
 *
 *   공유 메모리 = 두 프로그램이 같이 볼 수 있는 메모리 한 칸. 여기서는 /dev/shm/pong_view 파일.
 *   게임은 적기만 하고 뷰어는 읽기만 하므로, 뷰어를 언제 켜고 꺼도 게임은 영향을 받지 않는다.
 *
 * [매 프레임(1/60초)마다 하는 일]
 *   1. 게임이 아직 안 켜져 있으면 1초마다 칠판에 다시 연결해 본다
 *   2. 칠판에서 최신 게임 상태를 읽는다
 *   3. 공·패들을 부드럽게 움직일 위치를 계산한다 (interp.c)
 *   4. 1920x1080 가상 도화지에 그림을 그리고 (render.c), 모니터 크기에 맞춰 늘이거나 줄인다
 *
 * [실행 방법]
 *   ./pong_view                     전체 화면 (모니터 해상도에 맞춰 1920x1080 화면을 늘이거나 줄임)
 *   ./pong_view --window            1280x720 창으로 (개발할 때 터미널과 같이 보기)
 *   실행 중 F11 키                  전체 화면 ↔ 창 전환 (데스크톱 빌드만)
 *   ./pong_view --orient TR-v       화면 방향 (render.h 설명, 기본 TR-v = 세로 2x3)
 *   ./pong_view --shot a.png 5      5초 뒤 화면을 a.png 로 저장하고 끝냄 (테스트용)
 *   ESC 키                          끝내기
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "raylib.h"
#include "render.h"
#include "view_shm.h"

#ifndef VIEW_DRM
#define VIEW_DRM 0   /* Makefile 에서 DRM 빌드면 1: 데스크톱 없이 HDMI 에 바로 그림 */
#endif

/* 게임 프레임 번호가 이 시간(초) 동안 안 바뀌면 게임이 꺼진 것으로 본다 */
#define ALIVE_SEC 1.0

/* 데스크톱 빌드에서 전체 화면 켜기(on = 1)·끄기(on = 0) */
static void set_fullscreen(int on)
{
	int is_fullscreen_now = IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);

	if (on != is_fullscreen_now)
		ToggleBorderlessWindowed();
	if (on)
		HideCursor();   /* 전체 화면에서는 마우스 화살표를 숨김 */
	else
		ShowCursor();
}

int main(int argc, char **argv)
{
	const struct view_shm *board = NULL;   /* 게임과 같이 보는 칠판(공유 메모리). 아직 연결 전이면 NULL */
	struct game game;                     /* 칠판에서 읽어 온 최신 게임 상태 */
	struct interp motion;                 /* 공·패들을 부드럽게 움직이기 위한 기억 (interp.h) */
	uint32_t frame_no = 0;                /* 방금 읽은 게임 프레임 번호 */
	uint32_t last_frame_no = 0;           /* 바로 전에 읽은 프레임 번호 */
	double last_frame_change = 0.0;       /* 프레임 번호가 마지막으로 바뀐 시각 → 게임이 살아 있는지 판단 */
	double last_connect_try = -10.0;      /* 칠판 연결을 마지막으로 시도한 시각 */
	double start_time;                    /* 뷰어를 켠 시각 */
	int got_game = 0;                     /* 게임 상태를 한 번이라도 받았으면 1 */
	int start_fullscreen = 1;             /* 1 = 전체 화면으로 시작, 0 = 창으로 시작 */
	int i;
	const char *screenshot_file = NULL;   /* --shot 으로 받은 저장 파일 이름 */
	const char *orient = ORIENT_DEFAULT;  /* 화면 방향 코드 */
	double screenshot_after_sec = 0.0;    /* 몇 초 뒤에 화면을 저장할지 */

	/* ---- 1. 실행할 때 붙인 옵션 읽기 ---- */
	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--full") == 0)
			start_fullscreen = 1;
		else if (strcmp(argv[i], "--window") == 0)
			start_fullscreen = 0;
		else if (strcmp(argv[i], "--orient") == 0 && i + 1 < argc)
			orient = argv[++i];
		else if (strcmp(argv[i], "--shot") == 0 && i + 2 < argc) {
			screenshot_file = argv[i + 1];
			screenshot_after_sec = atof(argv[i + 2]);
			i += 2;
		}
	}

	if (!render_set_orient(orient)) {
		fprintf(stderr, "방향 코드가 잘못됨: %s (예: TR-v, TL-h)\n", orient);
		return 1;
	}
	memset(&game, 0, sizeof(game));
	memset(&motion, 0, sizeof(motion));

	/* ---- 2. 그림 창 열기 ---- */
	/* VSYNC: 모니터 새로고침에 맞춰 그려서 화면 찢어짐 방지 / MSAA 4X: 도형 가장자리를 매끄럽게 */
	SetConfigFlags(FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
	if (VIEW_DRM)
		InitWindow(VIEW_W, VIEW_H, "Pong Arena");   /* DRM 은 처음부터 HDMI 전체 화면 */
	else
		InitWindow(1280, 720, "Pong Arena");
	if (!IsWindowReady()) {
		fprintf(stderr, "그래픽 초기화 실패 (HDMI 연결, 데스크톱 실행 여부 확인)\n");
		return 1;
	}
	/* 데스크톱: 테두리 없는 창을 모니터 크기로 키워서 전체 화면처럼 씀
	 * (해상도를 바꾸지 않아서 노트북 화면이 1920x1080 이 아니어도 깨지지 않음) */
	if (!VIEW_DRM && start_fullscreen)
		set_fullscreen(1);
	SetTargetFPS(60);          /* 1초에 60번 그림 */
	SetExitKey(KEY_ESCAPE);    /* ESC 로 끝내기 */
	start_time = GetTime();

	/* ---- 3. 창이 닫힐 때까지 매 프레임 반복 ---- */
	while (!WindowShouldClose()) {
		double now = GetTime();   /* 지금 시각 (뷰어를 켠 뒤 지난 초) */
		float scale;              /* 가상 도화지(1920x1080)를 실제 창에 맞출 배율 */
		Camera2D fit = { 0 };     /* 도화지를 늘이고 가운데로 옮기는 설정 */

		if (!VIEW_DRM && IsKeyPressed(KEY_F11))
			set_fullscreen(!IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE));

		/* 3-1. 게임이 아직 안 켜졌으면 1초마다 칠판에 다시 연결해 봄 */
		if (!board && now - last_connect_try > 1.0) {
			board = view_shm_attach();
			last_connect_try = now;
		}

		/* 3-2. 칠판에서 최신 상태를 읽음. 프레임 번호가 바뀌었으면 게임이 살아 있는 것 */
		if (board && view_shm_read(board, &game, &frame_no)) {
			if (!got_game || frame_no != last_frame_no) {
				last_frame_no = frame_no;
				last_frame_change = now;
			}
			got_game = 1;
			interp_update(&motion, &game, now);   /* 3-3. 부드럽게 움직일 위치 계산 */
		}

		/* 3-4. 가상 도화지 1920x1080 을 실제 창 크기에 맞춤.
		 *      가로·세로 중 더 많이 줄여야 하는 쪽 배율을 써서 그림이 잘리지 않게 하고,
		 *      남는 공간은 양쪽(또는 위아래)에 똑같이 나눠 가운데 정렬한다 */
		scale = (float)GetScreenWidth() / VIEW_W;
		if ((float)GetScreenHeight() / VIEW_H < scale)
			scale = (float)GetScreenHeight() / VIEW_H;
		fit.zoom = scale;
		fit.offset.x = (GetScreenWidth() - VIEW_W * scale) / 2.0f;
		fit.offset.y = (GetScreenHeight() - VIEW_H * scale) / 2.0f;

		/* 3-5. 그리기 */
		BeginDrawing();
		ClearBackground(BLACK);
		BeginMode2D(fit);
		if (got_game)
			render_frame(&game, &motion, now, now - last_frame_change < ALIVE_SEC);
		else
			render_waiting(now);   /* 게임을 아직 못 찾음: "WAITING FOR GAME..." */
		EndMode2D();
		EndDrawing();

		/* --shot 옵션: 정한 시간이 지나면 화면을 그림 파일로 저장하고 끝냄 */
		if (screenshot_file && now - start_time >= screenshot_after_sec) {
			TakeScreenshot(screenshot_file);
			break;
		}
	}

	CloseWindow();
	return 0;
}
