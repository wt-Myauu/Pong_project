/*
 * pong_view.c — HDMI 뷰어: 공유 메모리에서 게임 상태를 읽어 60fps 로 그림
 *
 * 게임(pong)과는 별도 프로세스다. 언제 켜고 꺼도 게임에는 영향이 없다.
 *
 * 실행: ./pong_view            노트북: 1280x720 창 / 파이(DRM): 전체 화면
 *       ./pong_view --full     노트북에서도 1920x1080 전체 화면
 *       ./pong_view --orient TR-v      화면 방향 (render.h 설명, 기본 TR-v = 세로 2x3)
 *       ./pong_view --shot a.png 5    5초 뒤 화면을 a.png 로 저장하고 끝냄 (테스트용)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "raylib.h"
#include "render.h"
#include "view_shm.h"

#ifndef VIEW_FULL_DEFAULT
#define VIEW_FULL_DEFAULT 0   /* Makefile 에서 DRM 빌드면 1 */
#endif

/* 게임 프레임 번호가 이 시간 동안 안 바뀌면 게임이 꺼진 것으로 봄 */
#define ALIVE_SEC 1.0

int main(int argc, char **argv)
{
	const struct view_shm *shm = NULL;
	struct game g;
	struct interp ip;
	uint32_t fn = 0, last_fn = 0;
	double last_change = 0.0, last_try = -10.0, start;
	int have = 0, full = VIEW_FULL_DEFAULT, i;
	const char *shot = NULL;
	const char *orient = ORIENT_DEFAULT;
	double shot_sec = 0.0;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--full") == 0)
			full = 1;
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

	SetConfigFlags(FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT | (full ? FLAG_FULLSCREEN_MODE : 0));
	InitWindow(full ? VIEW_W : 1280, full ? VIEW_H : 720, "Pong Arena");
	if (!IsWindowReady()) {
		fprintf(stderr, "그래픽 초기화 실패 (HDMI 연결, 데스크톱 실행 여부 확인)\n");
		return 1;
	}
	SetTargetFPS(60);
	SetExitKey(KEY_ESCAPE);
	start = GetTime();

	while (!WindowShouldClose()) {
		double now = GetTime();
		float zoom;
		Camera2D cam = { 0 };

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
