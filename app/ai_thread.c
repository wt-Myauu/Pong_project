/*
 * ai_thread.c — AI 스레드: HARD(3단계) CPU 의 시뮬레이션을 로직 스레드와 다른 코어에서 계산
 *
 * 1. 로직 스레드(main)가 새 공마다 ai_req 에 게임 상태를 복사하고 ai_cond 로 깨움
 * 2. 잠금 밖에서 ai_search (수천 번 시뮬레이션) — 그동안 게임 프레임은 멈추지 않음
 * 3. 그 공이 아직 날아오는 중이면 cpu_target 을 결과로 바꿈
 */
#include <time.h>
#include "shared.h"

void *ai_thread(void *arg)
{
	struct shared *sh = arg;
	unsigned seed = (unsigned)time(NULL);   /* rand_r 용: 로직 스레드의 rand() 와 따로 */
	int done = 0;                           /* 마지막으로 계산한 요청 번호 */

	pthread_mutex_lock(&sh->lock);
	while (running) {
		struct game req;
		struct timespec t0, t1;
		int seq, target;

		if (sh->ai_seq == done) {
			pthread_cond_wait(&sh->ai_cond, &sh->lock);
			continue;
		}
		req = sh->ai_req;
		seq = sh->ai_seq;
		done = seq;
		pthread_mutex_unlock(&sh->lock);

		clock_gettime(CLOCK_MONOTONIC, &t0);
		target = ai_search(&req, &seed);
		clock_gettime(CLOCK_MONOTONIC, &t1);

		pthread_mutex_lock(&sh->lock);
		/* 계산하는 사이 다음 공으로 넘어갔거나 경기가 끝났으면 결과를 버림 */
		if (sh->game.cpu_ask == seq && sh->game.state == ST_PLAYING)
			sh->game.cpu_target = target;
		sh->ai_us = (t1.tv_sec - t0.tv_sec) * 1000000L + (t1.tv_nsec - t0.tv_nsec) / 1000;
	}
	pthread_mutex_unlock(&sh->lock);
	return NULL;
}
