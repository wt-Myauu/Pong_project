/*
 * shared.h — 스레드끼리 함께 쓰는 데이터와 스레드 함수
 *
 * 스레드 4개: 로직(main), 입력(input.c), 출력(output.c), AI(ai_thread.c)
 * game, in_delta, in_press, ai_* 는 lock 을 잡고 쓴다.
 * 규칙: 잠금 안에서는 복사·갱신만 하고, 장치 I/O 와 파일 쓰기는 잠금 밖에서 한다.
 */
#ifndef SHARED_H
#define SHARED_H

#include <pthread.h>
#include <signal.h>
#include "game.h"

/* 장치 fd 묶음 (열고 닫기는 main.c) */
struct devices {
	int rot[2];      /* [0] 1P, [1] 2P 로터리 */
	int matrix, led, lcd, buzzer;
};

/* ---------- 공유 데이터 ---------- */
struct shared {
	pthread_mutex_t lock;
	struct game game;      /* 로직이 바꾸고 출력이 복사해 감 */
	int in_delta[2];       /* 입력 스레드가 쌓고 로직이 가져가며 비움 */
	int in_press[2];
	struct devices dev;    /* 열고 닫기는 main, 읽기·쓰기는 각 스레드 */

	/* 3단계 CPU: 로직 스레드가 요청하고 AI 스레드가 계산 */
	pthread_cond_t ai_cond;   /* 새 요청이 오면 AI 스레드를 깨움 */
	struct game ai_req;       /* 요청할 때의 게임 상태 복사본 */
	int ai_seq;               /* 마지막으로 보낸 요청 번호 (game.cpu_ask) */
	long ai_us;               /* 마지막 계산에 걸린 시간 (µs) */
};

extern volatile sig_atomic_t running;   /* Ctrl+C 로 0 이 되면 모든 스레드가 끝남 */

/* ---------- 스레드 (arg = struct shared *) ---------- */
void *input_thread(void *arg);    /* input.c:  약 1ms 마다 로터리 2개 읽기 */
void *output_thread(void *arg);   /* output.c: 약 16ms 마다 매트릭스, LCD, LED, 부저 쓰기 */
void *ai_thread(void *arg);       /* ai_thread.c: 요청이 올 때 3단계 시뮬레이션 */

#endif /* SHARED_H */
