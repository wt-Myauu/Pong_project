/*
 * mock.c — 파이 없이 뷰어를 개발하기 위한 가짜 게임
 *
 * 진짜 게임 규칙(app/game.c)을 그대로 돌리고, 로터리 입력만 자동으로 만들어
 * 공유 메모리에 게임 상태를 쓴다. 장치 파일은 하나도 열지 않는다.
 *
 * 실행: ./pong_mock          1P, EASY
 *       ./pong_mock 2p       2P
 *       ./pong_mock 1p 2     1P, HARD (0 EASY, 1 NORMAL, 2 HARD)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "game.h"
#include "rank.h"
#include "view_shm.h"

static struct rank_table ranks;

/* 사람처럼 공을 따라가되, 가끔 한눈을 팔아 놓치게 함 */
struct bot {
	int err;        /* 이번 공에서 빗나갈 칸 수 */
	int last_dy;
	int wait;       /* 몇 프레임마다 한 칸 움직이는지 */
};

static int bot_delta(struct bot *b, const struct game *g, int p, int frame)
{
	int toward = (p == 0) ? (g->dy > 0) : (g->dy < 0);   /* 공이 나에게 오는 중인가 */
	int center = g->paddle[p] + PADDLE_LEN / 2;
	int target;

	if (g->dy != b->last_dy) {   /* 공 방향이 바뀌면 이번 공에서 실수할지 정함 */
		b->last_dy = g->dy;
		b->err = (rand() % 100 < 25) ? ((rand() % 2) ? 4 : -4) : 0;
	}
	target = toward ? g->ball_x + b->err : MATRIX_COLS / 2;
	if (frame % b->wait != 0)
		return 0;
	return (target > center) - (target < center);
}

int main(int argc, char **argv)
{
	struct view_shm *shm = view_shm_create();
	struct game g;
	struct bot bots[2] = { { 0, 0, 3 }, { 0, 0, 3 } };
	int want_menu = (argc > 1 && strcmp(argv[1], "2p") == 0) ? 1 : 0;
	int want_level = (argc > 2) ? atoi(argv[2]) % NUM_LEVELS : 0;
	int frame = 0, in_state = 0, old_state = -1;

	if (!shm) {
		perror("공유 메모리 만들기 실패 (다른 게임이나 pong_bridge recv 가 켜져 있으면 끄세요)");
		return 1;
	}
	srand(time(NULL));
	memset(&g, 0, sizeof(g));
	g.state = ST_MODE;
	printf("가짜 게임 시작: %s, level %d (Ctrl+C 로 끝)\n", want_menu ? "2P" : "1P", want_level);

	for (;;) {
		int delta[2] = { 0, 0 }, press[2] = { 0, 0 };

		if (g.state != old_state) {
			old_state = g.state;
			in_state = 0;
		}
		in_state++;
		frame++;

		switch (g.state) {
		case ST_MODE:   /* 1초 보여 주고 원하는 메뉴로 */
			if (in_state > 60) {
				if (g.menu != want_menu)
					delta[0] = 1;
				else if (in_state > 120)
					press[0] = 1;
			}
			break;
		case ST_LEVEL:
			if (in_state > 60) {
				if (g.level != want_level)
					delta[0] = 1;
				else if (in_state > 120)
					press[0] = 1;
			}
			break;
		case ST_COUNTDOWN:
		case ST_PLAYING:
			delta[0] = bot_delta(&bots[0], &g, 0, frame);
			if (g.mode == MODE_2P)
				delta[1] = bot_delta(&bots[1], &g, 1, frame);
			break;
		case ST_NAME:   /* 글자를 조금 돌리고 확정 */
			if (in_state % 40 == 20)
				delta[0] = rand() % 5;
			if (in_state % 40 == 0)
				press[0] = 1;
			break;
		default:
			break;   /* 결과·순위 화면은 시간이 지나면 저절로 넘어감 */
		}

		logic_tick(&g, &ranks, delta, press);
		g.need_save = 0;   /* 가짜 게임은 랭킹 파일을 쓰지 않음 */
		view_shm_publish(shm, &g);
		usleep(FRAME_MS * 1000);
	}
	return 0;
}
