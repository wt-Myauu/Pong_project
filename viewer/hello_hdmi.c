/*
 * hello_hdmi.c — 1단계: raylib 이 HDMI 에 그릴 수 있는지만 확인
 *
 * 화면에 움직이는 사각형, 해상도, FPS 를 띄우고 10초 뒤 끝난다.
 * 터미널에도 해상도와 평균 FPS 를 찍는다.
 */
#include <math.h>
#include <stdio.h>
#include "raylib.h"

int main(void)
{
	int frames = 0;
	double start;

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
