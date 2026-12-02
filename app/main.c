/*
 * main.c — 시작점과 로직 스레드 (담당: 이유찬)
 *
 * 1. 랭킹 파일 읽기
 * 2. 스레드 4개 생성 (입력, 화면, 사운드, 네트워크)
 * 3. main 이 로직 스레드가 되어 16ms 마다 switch(state)
 */
#include <stdio.h>
#include <signal.h>
#include <unistd.h>
#include <pthread.h>
#include "state.h"
#include "game.h"
#include "rank.h"
#include "threads.h"

#define FRAME_US 16000   /* 약 60fps (N-01) */

GameState       g_state;
pthread_mutex_t g_lock       = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t  g_sound_cond = PTHREAD_COND_INITIALIZER;
volatile int    g_running    = 1;

static void on_sigint(int sig)
{
	(void)sig;
	g_running = 0;
}

/* 효과음 요청: 로직 스레드가 부르고 사운드 스레드가 깨어난다 */
static void request_sound(GameState *s, SoundEvent ev)
{
	s->sound = ev;
	pthread_cond_signal(&g_sound_cond);
}

static void logic_tick(GameState *s)
{
	switch (s->state) {
	case ST_MENU:
		/* TODO: 로터리로 1P/2P 선택, 버튼으로 결정 (F-01) */
		break;
	case ST_NAME:
		/* TODO: 로터리로 A~Z, 버튼으로 한 글자씩 확정 (F-06) */
		break;
	case ST_COUNTDOWN:
		/* TODO: 3, 2, 1 (F-02) → request_sound(s, EV_COUNTDOWN) → ST_PLAYING */
		break;
	case ST_PLAYING:
		game_move_paddle(s, 0, s->rotary_delta[0]);
		game_move_paddle(s, 1, s->rotary_delta[1]);
		s->rotary_delta[0] = s->rotary_delta[1] = 0;
		if (game_step(s)) {
			/* TODO: 1P → ST_GAMEOVER, 2P → ST_WINNER */
		}
		if (s->sound != EV_NONE)
			request_sound(s, s->sound);
		break;
	case ST_GAMEOVER:
		/* TODO: 최종 점수 표시 → ST_RANK */
		break;
	case ST_RANK:
		/* TODO: rank_insert, rank_save (F-15, F-16) → 일정 시간 후 ST_MENU */
		break;
	case ST_WINNER:
		/* TODO: 승자 표시 (F-14) → 일정 시간 후 ST_MENU */
		break;
	}
}

int main(void)
{
	pthread_t th_input, th_display, th_sound, th_net;

	signal(SIGINT, on_sigint);
	signal(SIGPIPE, SIG_IGN);     /* 관객이 연결을 끊어도 죽지 않게 */

	rank_load();
	g_state.state = ST_MENU;

	pthread_create(&th_input,   NULL, input_thread,   NULL);
	pthread_create(&th_display, NULL, display_thread, NULL);
	pthread_create(&th_sound,   NULL, sound_thread,   NULL);
	pthread_create(&th_net,     NULL, net_thread,     NULL);

	while (g_running) {
		pthread_mutex_lock(&g_lock);
		logic_tick(&g_state);
		pthread_mutex_unlock(&g_lock);
		usleep(FRAME_US);
	}

	/* 종료: 기다리는 스레드를 깨우고 정리 */
	pthread_cond_broadcast(&g_sound_cond);
	pthread_join(th_input, NULL);
	pthread_join(th_display, NULL);
	pthread_join(th_sound, NULL);
	/* TODO: net 스레드는 accept() 에서 막혀 있을 수 있음 → 소켓을 닫아 깨우기 */
	pthread_join(th_net, NULL);
	return 0;
}
