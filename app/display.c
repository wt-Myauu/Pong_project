/*
 * display.c — 화면 스레드 (담당: 김유현)  요구사항 F-04, F-10, F-11, F-12
 *
 * g_state 를 복사한 뒤 잠금을 풀고,
 *   매트릭스: 48바이트 비트맵을 만들어 /dev/matrix 에 write
 *   LCD     : 상태별 글자를 /dev/lcd 에 출력 (이유찬의 LCD 드라이버)
 *   LED     : 목숨·레벨 게이지 10비트를 /dev/led 에 write (이유찬의 LED 드라이버)
 */
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include "state.h"
#include "threads.h"

static void build_bitmap(const GameState *s, unsigned char bmp[MATRIX_BYTES])
{
	memset(bmp, 0, MATRIX_BYTES);
	(void)s;
	/* TODO: 공, 패들(1P/2P), 1P 오른쪽 벽을 비트로 켜기 (비트 순서는 pong_dev.h 약속대로) */
}

void *display_thread(void *arg)
{
	GameState snap;
	unsigned char bmp[MATRIX_BYTES];

	(void)arg;
	/* TODO: /dev/matrix, /dev/lcd, /dev/led open */

	while (g_running) {
		pthread_mutex_lock(&g_lock);
		snap = g_state;                 /* 잠금 안에서는 복사만 */
		pthread_mutex_unlock(&g_lock);

		build_bitmap(&snap, bmp);
		/* TODO: write(matrix_fd, bmp, MATRIX_BYTES); */
		/* TODO: LCD — 바뀐 내용이 있을 때만 갱신 (LCD 는 느리다) */
		/* TODO: LED — 1P: 왼쪽 목숨, 오른쪽 레벨 게이지 (F-10) / 2P: 양쪽 목숨 (F-12) */

		usleep(16000);
	}

	/* TODO: close */
	return NULL;
}
