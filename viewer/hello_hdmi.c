/*
 * hello_hdmi.c — 1단계 확인용: 그림 라이브러리(raylib)가 HDMI 모니터에 그릴 수 있는지만 본다
 *
 * [왜 따로 있나]
 *   뷰어(pong_view)가 안 뜰 때, 문제가 "모니터·그래픽 설정"인지 "뷰어 코드"인지 나누기 위해서다.
 *   이 프로그램이 잘 뜨면 그래픽 설정은 정상이다.
 *
 * [하는 일]
 *   화면에 하늘색 사각형이 좌우로 오가고, 해상도와 FPS(1초에 그린 횟수)를 띄운 뒤 10초 뒤 끝난다.
 *   끝나면 터미널에도 해상도와 평균 FPS 를 찍는다. 60 근처면 정상이다.
 */
#include <math.h>
#include <stdio.h>
#include "raylib.h"

int main(void)
{
	int frames = 0;   /* 지금까지 그린 장면 수 (평균 FPS 계산용) */
	double start;     /* 시작한 시각 */

	SetConfigFlags(FLAG_VSYNC_HINT);
	InitWindow(1920, 1080, "hello_hdmi");
	if (!IsWindowReady()) {
		fprintf(stderr, "창(HDMI) 초기화 실패\n");
		return 1;
	}
	SetTargetFPS(60);
	start = GetTime();

	while (!WindowShouldClose() && GetTime() - start < 10.0) {
		float t = (float)(GetTime() - start);
		/* 사인(sin) 곡선으로 사각형이 화면 왼쪽 끝 ↔ 오른쪽 끝을 부드럽게 오감 */
		int x = (int)((GetScreenWidth() - 200) * (0.5f + 0.5f * sinf(t * 2.0f)));

		BeginDrawing();
		ClearBackground((Color){ 10, 14, 30, 255 });
		DrawRectangle(x, GetScreenHeight() / 2 - 100, 200, 200, (Color){ 0, 200, 255, 255 });
		DrawText(TextFormat("%d x %d   FPS %d", GetScreenWidth(), GetScreenHeight(), GetFPS()),
			 40, 40, 40, RAYWHITE);
		DrawText("raylib OK", 40, 100, 40, GREEN);
		EndDrawing();
		frames++;
	}

	printf("해상도 %d x %d, 평균 %.1f FPS\n", GetScreenWidth(), GetScreenHeight(),
	       frames / (GetTime() - start));
	CloseWindow();
	return 0;
}
