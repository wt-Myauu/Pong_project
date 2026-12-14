/*
 * main.c — 퐁 게임 (1P: 사람 vs CPU, 2P: 사람 vs 사람)
 *
 * 1. 장치 열기, 랭킹 파일 읽기
 * 2. 입력·출력 스레드 생성
 * 3. main 이 로직 스레드가 되어 16ms 마다 logic_tick
 *
 * 빌드: make (라즈베리 파이에서)
 */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "pong_dev.h"
#include "rank.h"
#include "shared.h"
#include "view_shm.h"

volatile sig_atomic_t running = 1;

static struct shared sh = { .lock = PTHREAD_MUTEX_INITIALIZER };
static struct rank_table ranks;   /* 로직 스레드(main)만 씀 */

static void on_sigint(int sig)
{
	(void)sig;
	running = 0;
}

/* 장치 파일을 모두 열고, 하나라도 실패하면 어떤 장치인지 알려 줌 */
static int open_devices(struct devices *d)
{
	struct { int *fd; const char *path; int flags; } devs[] = {
		{ &d->rot[0], DEV_ROTARY0, O_RDONLY },
		{ &d->rot[1], DEV_ROTARY1, O_RDONLY },
		{ &d->matrix, DEV_MATRIX,  O_WRONLY },
		{ &d->led,    DEV_LED,     O_WRONLY },
		{ &d->lcd,    DEV_LCD,     O_WRONLY },
		{ &d->buzzer, DEV_BUZZER,  O_WRONLY },
	};
	int n = sizeof(devs) / sizeof(devs[0]);
	int i;

	for (i = 0; i < n; i++)
		*devs[i].fd = -1;
	for (i = 0; i < n; i++) {
		*devs[i].fd = open(devs[i].path, devs[i].flags);
		if (*devs[i].fd < 0) {
			perror(devs[i].path);
			return -1;
		}
	}
	return 0;
}

/* 열린 것만 닫음 */
static void close_devices(const struct devices *d)
{
	int fds[] = { d->rot[0], d->rot[1], d->matrix, d->led, d->lcd, d->buzzer };
	int i;

	for (i = 0; i < 6; i++)
		if (fds[i] >= 0)
			close(fds[i]);
}

int main(void)
{
	pthread_t th_input, th_output;
	struct view_shm *view;

	if (open_devices(&sh.dev) < 0) {
		fprintf(stderr, "드라이버 모듈(insmod)이 올라가 있는지 확인하세요\n");
		close_devices(&sh.dev);
		return 1;
	}

	signal(SIGINT, on_sigint);
	srand(time(NULL));
	rank_load(&ranks, RANK_FILE);
	sh.game.state = ST_MODE;

	/* HDMI 뷰어용 공유 메모리. 실패해도 게임은 그대로 진행 */
	view = view_shm_create();
	if (!view)
		perror("HDMI 뷰어 공유 메모리 없음, 게임은 계속 (pong_mock 이 켜져 있으면 끄세요)");

	pthread_create(&th_input, NULL, input_thread, &sh);
	pthread_create(&th_output, NULL, output_thread, &sh);

	while (running) {
		int save;
		struct game snap;

		pthread_mutex_lock(&sh.lock);
		logic_tick(&sh.game, &ranks, sh.in_delta, sh.in_press);
		memset(sh.in_delta, 0, sizeof(sh.in_delta));
		memset(sh.in_press, 0, sizeof(sh.in_press));
		save = sh.game.need_save;
		sh.game.need_save = 0;
		snap = sh.game;
		pthread_mutex_unlock(&sh.lock);

		view_shm_publish(view, &snap);   /* 뷰어를 기다리지 않음 (잠금 없음) */

		if (save)
			rank_save(&ranks, RANK_FILE);   /* 파일 쓰기는 잠금 밖에서 */
		usleep(FRAME_MS * 1000);
	}

	pthread_join(th_input, NULL);
	pthread_join(th_output, NULL);
	close_devices(&sh.dev);
	return 0;
}
