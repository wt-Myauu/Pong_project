/*
 * mock.c — 라즈베리 파이 없이 뷰어를 개발하기 위한 "가짜 게임"
 *
 * [왜 필요한가]
 *   뷰어를 고칠 때마다 파이에 부품을 꽂고 진짜 게임을 켜기는 번거롭다.
 *   이 프로그램은 노트북에서 진짜 게임 규칙(app/game.c)을 그대로 돌리고,
 *   로터리(손잡이) 입력만 컴퓨터가 알아서 만들어 넣는다. 결과를 공유 메모리 칠판에
 *   적으므로, 뷰어(pong_view)는 진짜 게임인지 가짜 게임인지 구분하지 못하고 똑같이 그린다.
 *   LED·LCD 같은 장치는 하나도 쓰지 않는다.
 *
 * [실행]
 *   ./pong_mock          1인 모드(1P VS CPU), EASY
 *   ./pong_mock 2p       2인 모드(1P VS 2P)
 *   ./pong_mock 1p 2     1인 모드, HARD (0 EASY, 1 NORMAL, 2 HARD)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "game.h"
#include "rank.h"
#include "view_shm.h"

static struct rank_table ranks;   /* 순위표 (가짜 게임은 파일에 저장하지 않음) */

/* 사람 흉내를 내는 자동 플레이어: 공을 따라가되, 가끔 한눈을 팔아 놓치기도 함 */
struct bot {
	int aim_error;       /* 이번 공에서 일부러 빗나갈 칸 수 (0 이면 정확히 따라감) */
	int last_ball_dir;   /* 바로 전에 본 공의 위아래 방향 */
	int move_every;      /* 몇 프레임마다 한 칸씩 움직이는지 (클수록 느림) */
};

/* 이번 프레임에 패들을 어느 쪽으로 움직일지: -1 왼쪽, 0 그대로, +1 오른쪽 (손잡이를 돌린 것처럼)
 * who = 0 이면 아래쪽 1P, 1 이면 위쪽 2P */
static int bot_delta(struct bot *b, const struct game *g, int who, int frame)
{
	int ball_coming = (who == 0) ? (g->dy > 0) : (g->dy < 0);   /* 공이 나에게 오는 중인가 */
	int center = g->paddle[who] + PADDLE_LEN / 2;               /* 내 패들의 가운데 칸 */
	int target;                                                 /* 가고 싶은 칸 */

	if (g->dy != b->last_ball_dir) {   /* 공 방향이 바뀌면, 이번 공에서 실수할지 정함 (25% 확률) */
		b->last_ball_dir = g->dy;
		b->aim_error = (rand() % 100 < 25) ? ((rand() % 2) ? 4 : -4) : 0;
	}
	/* 공이 오고 있으면 공 쪽(+실수)으로, 아니면 가운데로 돌아가서 기다림 */
	target = ball_coming ? g->ball_x + b->aim_error : MATRIX_COLS / 2;
	if (frame % b->move_every != 0)
		return 0;
	return (target > center) - (target < center);   /* 목표가 오른쪽이면 +1, 왼쪽이면 -1, 같으면 0 */
}

int main(int argc, char **argv)
{
	struct view_shm *board = view_shm_create();   /* 뷰어와 같이 보는 칠판(공유 메모리) 만들기 */
	struct game g;
	struct bot bots[2] = { { 0, 0, 3 }, { 0, 0, 3 } };   /* [0] 1P, [1] 2P: 둘 다 3프레임마다 한 칸 */
	int want_mode = (argc > 1 && strcmp(argv[1], "2p") == 0) ? 1 : 0;   /* 0 = 1P VS CPU, 1 = 1P VS 2P */
	int want_level = (argc > 2) ? atoi(argv[2]) % NUM_LEVELS : 0;
	int frame = 0, frames_in_state = 0, prev_state = -1;

	if (!board) {
		perror("공유 메모리 만들기 실패 (다른 게임이나 pong_bridge recv 가 켜져 있으면 끄세요)");
		return 1;
	}
	srand(time(NULL));
	memset(&g, 0, sizeof(g));
	g.state = ST_MODE;
	printf("가짜 게임 시작: %s, level %d (Ctrl+C 로 끝)\n", want_mode ? "2P" : "1P", want_level);

	/* 진짜 게임처럼 16ms(한 프레임)마다 한 번씩 영원히 반복 */
	for (;;) {
		int delta[2] = { 0, 0 };   /* 손잡이를 돌린 양 (1P, 2P) */
		int press[2] = { 0, 0 };   /* 손잡이를 눌렀나 (1P, 2P) */

		/* 게임 단계가 바뀌면 "이 단계에서 지난 프레임 수"를 0부터 다시 셈 */
		if (g.state != prev_state) {
			prev_state = g.state;
			frames_in_state = 0;
		}
		frames_in_state++;
		frame++;

		/* 지금 게임 단계에 맞춰 손잡이 입력을 흉내 냄 */
		switch (g.state) {
		case ST_MODE:   /* 모드 메뉴: 1초 보여 준 뒤 원하는 모드로 돌리고, 1초 더 있다가 누름 */
			if (frames_in_state > 60) {
				if (g.menu != want_mode)
					delta[0] = 1;
				else if (frames_in_state > 120)
					press[0] = 1;
			}
			break;
		case ST_LEVEL:  /* 난이도 메뉴: 위와 같은 방식 */
			if (frames_in_state > 60) {
				if (g.level != want_level)
					delta[0] = 1;
				else if (frames_in_state > 120)
					press[0] = 1;
			}
			break;
		case ST_COUNTDOWN:
		case ST_PLAYING:   /* 경기 중: 자동 플레이어가 패들을 움직임 (2인 모드면 둘 다) */
			delta[0] = bot_delta(&bots[0], &g, 0, frame);
			if (g.mode == MODE_2P)
				delta[1] = bot_delta(&bots[1], &g, 1, frame);
			break;
		case ST_NAME:   /* 이름 입력: 글자를 조금 돌리고 확정 */
			if (frames_in_state % 40 == 20)
				delta[0] = rand() % 5;
			if (frames_in_state % 40 == 0)
				press[0] = 1;
			break;
		default:
			break;   /* 결과·순위 화면은 시간이 지나면 저절로 넘어감 */
		}

		logic_tick(&g, &ranks, delta, press);   /* 진짜 게임 규칙으로 한 프레임 진행 */
		g.need_save = 0;                        /* 가짜 게임은 랭킹 파일을 쓰지 않음 */
		view_shm_publish(board, &g);            /* 결과를 칠판에 적음 → 뷰어가 읽어 감 */
		usleep(FRAME_MS * 1000);                /* 16ms 쉼 */
	}
	return 0;
}
