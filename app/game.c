/*
 * game.c — 퐁 게임 규칙 (담당: 이유찬)
 * 장치 I/O 없음. 요구사항 F-04, F-07~F-09, F-12, F-13
 */
#include "game.h"

void game_reset(GameState *s, GameMode mode)
{
	s->mode   = mode;
	s->ball_x = MATRIX_COLS / 2;
	s->ball_y = MATRIX_ROWS / 2;
	s->dx     = -1;
	s->dy     = 1;
	s->paddle[0] = s->paddle[1] = (MATRIX_ROWS - PADDLE_LEN) / 2;

	s->hits  = 0;
	s->score = 0;
	s->level = 1;

	s->lives[0] = LIVES_MAX;
	s->lives[1] = (mode == MODE_2P) ? LIVES_MAX : 0;
	s->winner   = 0;
	s->sound    = EV_NONE;
}

void game_move_paddle(GameState *s, int player, int delta)
{
	int y = s->paddle[player] + delta;

	if (y < 0)
		y = 0;
	if (y > MATRIX_ROWS - PADDLE_LEN)
		y = MATRIX_ROWS - PADDLE_LEN;
	s->paddle[player] = y;
}

int game_step(GameState *s)
{
	/* TODO: 레벨에 따라 공 속도 조절 (F-08) — 몇 프레임마다 한 칸 움직일지 */

	s->ball_x += s->dx;
	s->ball_y += s->dy;

	/* 위아래 벽 반사 (F-04) */
	if (s->ball_y <= 0 || s->ball_y >= MATRIX_ROWS - 1)
		s->dy = -s->dy;

	/* TODO: 왼쪽 패들 충돌 판정
	 *   맞으면: hits++, score += level (F-07), 5번마다 level++ (F-08), sound = EV_HIT / EV_LEVELUP
	 *   놓치면: lives[0]--, sound = EV_MISS (F-09, F-12)
	 */

	/* TODO: 오른쪽
	 *   1P: 벽 반사 (F-07)
	 *   2P: 오른쪽 패들 충돌 판정, 놓치면 lives[1]-- (F-12)
	 */

	/* TODO: 종료 판정
	 *   1P: lives[0] == 0 → 게임 오버 (F-09)
	 *   2P: 한쪽 lives == 0 → winner 설정 (F-13)
	 */
	return 0;
}
