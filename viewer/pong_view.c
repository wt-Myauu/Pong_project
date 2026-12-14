/*
 * pong_view.c — HDMI 뷰어: 공유 메모리에서 게임 상태를 읽어 60fps 로 그림
 *
 * 게임(pong)과는 별도 프로세스다. 언제 켜고 꺼도 게임에는 영향이 없다.
 *
 * 실행: ./pong_view            전체 화면 (모니터 해상도에 맞춰 1920x1080 화면을 늘이거나 줄임)
 *       ./pong_view --window   1280x720 창으로 (개발할 때 터미널과 같이 보기)
 *       실행 중 F11 키         전체 화면 ↔ 창 전환 (데스크톱 빌드만)
 *       ./pong_view --orient TR-v      화면 방향 (render.h 설명, 기본 TR-v = 세로 2x3)
 *       ./pong_view --shot a.png 5    5초 뒤 화면을 a.png 로 저장하고 끝냄 (테스트용)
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

/* 게임 프레임 번호가 이 시간 동안 안 바뀌면 게임이 꺼진 것으로 봄 */
#define ALIVE_SEC 1.0

/* 데스크톱 빌드에서 전체 화면 켜기·끄기 */
static void set_fullscreen(int on)
{
	int now_on = IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);

	if (on != now_on)
		ToggleBorderlessWindowed();
	if (on)
		HideCursor();
	else
		ShowCursor();
}

int main(int argc, char **argv)
{
	const struct view_shm *shm = NULL;
	struct game g;
	struct interp ip;
	uint32_t fn = 0, last_fn = 0;
	double last_change = 0.0, last_try = -10.0, start;
	int have = 0, full = 1, i;
	const char *shot = NULL;
	const char *orient = ORIENT_DEFAULT;
	double shot_sec = 0.0;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--full") == 0)
			full = 1;
		else if (strcmp(argv[i], "--window") == 0)
			full = 0;
		else if (strcmp(argv[i], "--orient") == 0 && i + 1 < argc)
			orient = argv[++i];
		else if (strcmp(argv[i], "--shot") == 0 && i + 2 < argc) {
			shot = argv[i + 1];
			shot_sec = atof(argv[i + 2]);
			i += 2;
		}
	}

	if (!render_set_orient(orient)) {
		fprintf(stderr, "방향 코드가 잘못됨: %s (예: TR-v, TL-h)\n", orient);
		return 1;
	}
	memset(&g, 0, sizeof(g));
	memset(&ip, 0, sizeof(ip));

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
	if (!VIEW_DRM && full)
		set_fullscreen(1);
	SetTargetFPS(60);
	SetExitKey(KEY_ESCAPE);
	start = GetTime();

	while (!WindowShouldClose()) {
		double now = GetTime();
		float zoom;
		Camera2D cam = { 0 };

		if (!VIEW_DRM && IsKeyPressed(KEY_F11))
			set_fullscreen(!IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE));

		/* 게임이 아직 안 켜졌으면 1초마다 다시 붙어 봄 */
		if (!shm && now - last_try > 1.0) {
			shm = view_shm_attach();
			last_try = now;
		}
		if (shm && view_shm_read(shm, &g, &fn)) {
			if (!have || fn != last_fn) {
				last_fn = fn;
				last_change = now;
			}
			have = 1;
			interp_update(&ip, &g, now);
		}

		/* 가상 화면 1920x1080 을 실제 창 크기에 맞춰 늘이거나 줄임 */
		zoom = (float)GetScreenWidth() / VIEW_W;
		if ((float)GetScreenHeight() / VIEW_H < zoom)
			zoom = (float)GetScreenHeight() / VIEW_H;
		cam.zoom = zoom;
		cam.offset.x = (GetScreenWidth() - VIEW_W * zoom) / 2.0f;
		cam.offset.y = (GetScreenHeight() - VIEW_H * zoom) / 2.0f;

		BeginDrawing();
		ClearBackground(BLACK);
		BeginMode2D(cam);
		if (have)
			render_frame(&g, &ip, now, now - last_change < ALIVE_SEC);
		else
			render_waiting(now);
		EndMode2D();
		EndDrawing();

		if (shot && now - start >= shot_sec) {
			TakeScreenshot(shot);
			break;
		}
	}

	CloseWindow();
	return 0;
}
