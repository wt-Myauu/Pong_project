/*
 * ============================================================================
 *  test_rotary.c — 로터리 드라이버 단독 테스트 (담당: 김준식)
 * ============================================================================
 *
 * [목적]
 *   rotary.ko 가 제대로 동작하는지 게임 없이 혼자 확인한다.
 *   (2차 면담 평가: "팀원 각자 맡은 드라이버가 단독으로 동작하는가")
 *
 * [사용법] 라즈베리 파이에서
 *   sudo insmod rotary.ko
 *   sudo ./test_rotary
 *   → 1P·2P 엔코더를 돌리면 돌린 칸 수와 누적 위치가, 노브를 누르면 누른 횟수가
 *     출력된다. Ctrl+C 로 종료.
 *
 * [확인할 것]
 *   1) 시계 방향은 +, 반시계 방향은 - 로 나오는가
 *      → 반대면: sudo rmmod rotary && sudo insmod rotary.ko invert=1
 *   2) 딸깍 한 칸에 정확히 1 씩 바뀌는가
 *      → 한 칸에 2 씩 바뀌거나 반 칸에 1 씩 바뀌면 steps_per_detent=2 로 다시 적재
 *   3) 1P 를 돌렸는데 2P 값이 바뀌지 않는가 (반대도 확인)
 *      → 바뀌면 배선(핀 번호)을 확인
 *   4) 노브를 한 번 누르면 "누름 1" 이 딱 한 번만 나오는가
 *      → 2번 이상 나오면: sudo rmmod rotary && sudo insmod rotary.ko debounce_ms=30
 * ============================================================================
 */
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>      /* open */
#include <unistd.h>     /* read, close, usleep */
#include <signal.h>     /* Ctrl+C 처리 */
#include "pong_dev.h"   /* DEV_ROTARY0, DEV_ROTARY1, struct rotary_data */

/* Ctrl+C 를 누르면 0 이 되어 반복문이 끝난다 */
static volatile sig_atomic_t running = 1;

static void on_sigint(int sig)
{
	(void)sig;
	running = 0;
}

int main(void)
{
	const char *path[2] = { DEV_ROTARY0, DEV_ROTARY1 };  /* [0] = 1P, [1] = 2P */
	int fd[2];
	int pos[2] = { 0, 0 };   /* 시작부터 지금까지 돌린 칸 수 합계 (패들 위치처럼 생각) */
	int i;

	/* 1. 장치 파일 2개 열기 */
	for (i = 0; i < 2; i++) {
		fd[i] = open(path[i], O_RDONLY);
		if (fd[i] < 0) {
			/* 대부분 insmod 를 안 했거나 sudo 없이 실행한 경우 */
			perror(path[i]);
			return 1;
		}
	}

	signal(SIGINT, on_sigint);
	printf("엔코더를 돌리거나 눌러 보세요. (Ctrl+C 로 종료)\n");

	/* 2. 10ms 마다 두 엔코더를 읽어서, 돌린 게 있으면 출력 */
	while (running) {
		for (i = 0; i < 2; i++) {
			struct rotary_data d;

			/* 드라이버가 1ms 마다 모아 둔 회전량을 가져온다 (가져가면 드라이버 쪽은 0) */
			if (read(fd[i], &d, sizeof(d)) != (ssize_t)sizeof(d)) {
				perror("read");
				running = 0;
				break;
			}

			if (d.delta != 0) {          /* 0 이면 안 돌린 것이라 출력 생략 */
				pos[i] += d.delta;
				printf("%dP: %+d  (누적 %d)\n", i + 1, (int)d.delta, pos[i]);
				fflush(stdout);
			}
			if (d.pressed != 0) {        /* 노브를 누른 경우 */
				printf("%dP: 누름 %d\n", i + 1, (int)d.pressed);
				fflush(stdout);
			}
		}
		usleep(10000);   /* 10ms 쉬기. 드라이버가 그 사이 회전을 모아 두므로 놓치지 않는다 */
	}

	/* 3. 정리 */
	for (i = 0; i < 2; i++)
		close(fd[i]);
	printf("\n종료: 1P 누적 %d, 2P 누적 %d\n", pos[0], pos[1]);
	return 0;
}
