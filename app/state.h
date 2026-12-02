/*
 * state.h — 스레드끼리 공유하는 게임 상태
 *
 * 모든 스레드는 g_state 를 g_lock 하나로 보호해서 쓴다 (N-04).
 * 규칙: 잠금 안에서는 복사·갱신만 하고, 장치 I/O 나 네트워크 전송은 잠금 밖에서 한다.
 */
#ifndef STATE_H
#define STATE_H

#include <pthread.h>
#include "pong_dev.h"

#define LIVES_MAX      5
#define PADDLE_LEN     3
#define HITS_PER_LEVEL 5

/* 4장 게임 시나리오의 7개 상태 */
typedef enum {
	ST_MENU,
	ST_NAME,
	ST_COUNTDOWN,
	ST_PLAYING,
	ST_GAMEOVER,
	ST_RANK,
	ST_WINNER,
} GameStateId;

typedef enum { MODE_1P = 1, MODE_2P = 2 } GameMode;

/* 사운드 스레드에 알릴 이벤트 */
typedef enum {
	EV_NONE,
	EV_COUNTDOWN,
	EV_HIT,
	EV_MISS,
	EV_LEVELUP,
	EV_GAMEOVER,
	EV_NEWRECORD,
} SoundEvent;

typedef struct {
	GameStateId state;
	GameMode    mode;

	/* 경기장 (0 ~ MATRIX_COLS-1, 0 ~ MATRIX_ROWS-1) */
	int ball_x, ball_y;
	int dx, dy;
	int paddle[2];          /* [0] = 왼쪽(1P), [1] = 오른쪽(2P) 패들의 위쪽 y */

	/* 1P */
	int hits;               /* 받아친 횟수 */
	int score;              /* 레벨 가중 점수 */
	int level;

	/* 목숨 */
	int lives[2];           /* [0] = 1P, [1] = 2P */

	/* 상태별 정보 */
	int  countdown;         /* 3, 2, 1 */
	char name[4];           /* 이니셜 3글자 + '\0' */
	int  name_pos;          /* 지금 입력 중인 글자 위치 0~2 */
	int  rank;              /* 이번 기록의 순위, 0 = 순위권 밖 */
	int  winner;            /* 1 또는 2 */

	/* 입력 (입력 스레드가 채움) */
	int rotary_delta[2];
	int button_pressed[2];

	/* 사운드 (로직 스레드가 채우고 사운드 스레드가 비움) */
	SoundEvent sound;
} GameState;

extern GameState       g_state;
extern pthread_mutex_t g_lock;
extern pthread_cond_t  g_sound_cond;   /* 사운드 스레드 깨우기 */
extern volatile int    g_running;

#endif /* STATE_H */
