/*
 * game.c — 게임 규칙: 서브, 패들 충돌, 실점, 상태 전환, CPU 상대
 *
 * 경기장: 가로 24칸(x) × 세로 16칸(y)
 *   패들은 위(y = TOP_Y)와 아래(y = BOTTOM_Y) 줄에 가로로 붙어 좌우로 움직임
 *   공은 위아래로 오가고, 왼쪽·오른쪽 벽에 튕김
 *
 * 흐름: 플레이어 선택 → (1P) 난이도 선택 → 카운트다운 → 경기
 *       1P 승리: 걸린 시간 표시 + 이니셜 입력 → 난이도별 랭킹(시간이 짧을수록 위)
 *       1P 패배, 2P 종료: 결과 표시 후 플레이어 선택으로
 *
 * 밖에서 부르는 함수는 logic_tick 하나뿐이고, 나머지는 모두 이 파일 안에서만 쓴다.
 */
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "rank.h"

/* ---------- CPU 난이도 값: 난이도를 조정할 때는 이 표만 고친다 ---------- */
struct cpu_level {
	int react_y;     /* 위로 오는 공이 이 y 까지 올라오면 움직이기 시작 */
	int move_ticks;  /* 패들이 몇 프레임마다 한 칸 움직이는지 */
	int miss_pct;    /* 목표를 일부러 빗나가게 할 확률(%) */
};

/* 지금은 세 난이도 모두 1단계 값, 난이도별 값은 정해지면 수정
 * 공이 1P 패들에서 튕겨 나오자마자(y = 14) 반응하고 6프레임마다 한 칸 움직이면,
 * 공이 CPU 줄에 닿기 전까지 패들이 12칸 움직일 수 있어 가장 먼 끝까지 닿는다.
 * 그래서 CPU 가 놓치는 건 miss_pct 로 일부러 빗나갈 때뿐이다. */
static const struct cpu_level CPU_LEVELS[NUM_LEVELS] = {
	{ BOTTOM_Y - 1, 6, 25 },   /* EASY */
	{ BOTTOM_Y - 1, 6, 25 },   /* NORMAL */
	{ BOTTOM_Y - 1, 6, 25 },   /* HARD */
};

/* ---------- 공과 패들 ---------- */

static int wrap(int v, int n)
{
	return ((v % n) + n) % n;
}

/* 패들을 delta 칸 움직임 (경기장 밖으로 나가지 않게) */
static void move_paddle(struct game *s, int p, int delta)
{
	int x = s->paddle[p] + delta;

	if (x < 0)
		x = 0;
	if (x > MATRIX_COLS - PADDLE_LEN)
		x = MATRIX_COLS - PADDLE_LEN;
	s->paddle[p] = x;
}

/* 공을 좌우로 한 칸. 왼쪽·오른쪽 벽에 닿으면 입사각 = 반사각으로 튕김 */
static void step_x(int *x, int *dx)
{
	int nx = *x + *dx;

	if (nx < 0 || nx > MATRIX_COLS - 1) {
		*dx = -*dx;
		nx = *x + *dx;
	}
	*x = nx;
}

/* ---------- CPU 상대 (위쪽 패들) ---------- */

/* 공이 CPU 패들 줄에 들어올 때의 x 를 미리 계산 */
static int predict_x(const struct game *s)
{
	int x = s->ball_x, y = s->ball_y, dx = s->dx;

	while (y > TOP_Y) {
		y--;
		step_x(&x, &dx);
	}
	return x;
}

/* CPU 쪽으로 새 공이 갈 때마다 이번에 빗나갈지 정함 */
static void cpu_new_ball(struct game *s)
{
	if (s->mode == MODE_1P && rand() % 100 < CPU_LEVELS[s->level].miss_pct)
		s->cpu_err = (rand() % 2) ? 2 : -2;
	else
		s->cpu_err = 0;
}

/* 한 프레임마다 불러서 CPU 패들을 움직임 */
static void cpu_update(struct game *s)
{
	const struct cpu_level *lv = &CPU_LEVELS[s->level];
	int center = s->paddle[1] + PADDLE_LEN / 2;
	int target;

	if (s->dy < 0 && s->ball_y <= lv->react_y)
		target = predict_x(s) + s->cpu_err;
	else
		target = MATRIX_COLS / 2;   /* 공이 멀면 가운데로 돌아감 */

	if (++s->cpu_tick < lv->move_ticks)
		return;
	s->cpu_tick = 0;

	if (target < center)
		move_paddle(s, 1, -1);
	else if (target > center)
		move_paddle(s, 1, 1);
}

/* ---------- 경기 진행 ---------- */

/* 서브하는 쪽 패들 가운데 바로 앞에서 공이 출발
 * dy: +1 이면 위(CPU 또는 2P)가 서브해 아래(1P) 쪽으로, -1 이면 아래(1P)가 서브해 위쪽으로 */
static void serve(struct game *s, int dy)
{
	int server = (dy > 0) ? 1 : 0;

	s->ball_x = s->paddle[server] + PADDLE_LEN / 2;
	s->ball_y = (server == 1) ? TOP_Y + 1 : BOTTOM_Y - 1;
	s->dx = (rand() % 2) ? 1 : -1;
	s->dy = dy;
	if (dy < 0)
		cpu_new_ball(s);
}

/* 패들의 맞은 칸(0 왼쪽, 1 가운데, 2 오른쪽)에 따라 나가는 방향이 정해짐
 * 왼쪽 → 왼쪽 45°, 가운데 → 직진, 오른쪽 → 오른쪽 45° */
static void bounce(struct game *s, int cell)
{
	s->dx = cell - 1;
}

static void match_end(struct game *s)
{
	if (s->mode == MODE_1P && s->winner == 0) {
		s->state = ST_NAME;
		strcpy(s->name, "AAA");
		s->name_pos = 0;
	} else {
		s->state = ST_RESULT;
		s->msg = MSG_FRAMES;
	}
}

/* 공이 패들 줄에 들어갈 칸이나 지금 칸이 패들에 닿으면 맞은 것 */
static void paddle_check(struct game *s, int p)
{
	int nx = s->ball_x, ndx = s->dx;
	int cell;

	step_x(&nx, &ndx);
	cell = nx - s->paddle[p];
	if (cell < 0 || cell >= PADDLE_LEN)
		cell = s->ball_x - s->paddle[p];   /* 패들 모서리에 스친 공도 맞은 걸로 */

	if (cell >= 0 && cell < PADDLE_LEN) {
		bounce(s, cell);
		s->dy = -s->dy;
		s->ball_y += s->dy;
		step_x(&s->ball_x, &s->dx);
		s->beep = 3;
		if (p == 0)
			cpu_new_ball(s);
		return;
	}

	/* 놓치면 공이 패들 줄까지 들어간 모습을 잠깐 보여 줌 */
	s->ball_y += s->dy;
	s->ball_x = nx;
	s->lives[p]--;
	s->beep = 15;
	if (s->lives[p] == 0) {
		s->winner = 1 - p;
		match_end(s);
	} else {
		s->pause = 30;
		s->serve_dy = (p == 0) ? 1 : -1;   /* 점수를 딴 쪽이 실점한 쪽으로 서브 */
	}
}

static void ball_move(struct game *s)
{
	if (s->dy > 0 && s->ball_y == BOTTOM_Y - 1) {
		paddle_check(s, 0);
		return;
	}
	if (s->dy < 0 && s->ball_y == TOP_Y + 1) {
		paddle_check(s, 1);
		return;
	}
	s->ball_y += s->dy;
	step_x(&s->ball_x, &s->dx);
}

static void match_start(struct game *s, int mode)
{
	s->mode = mode;
	s->paddle[0] = s->paddle[1] = (MATRIX_COLS - PADDLE_LEN) / 2;
	s->lives[0] = s->lives[1] = LIVES_MAX;
	s->ball_x = MATRIX_COLS / 2;
	s->ball_y = MATRIX_ROWS / 2;
	s->pause = 0;
	s->frames = 0;
	s->state = ST_COUNTDOWN;
	s->countdown = COUNTDOWN_FRAMES;
}

/* ---------- 한 프레임 ---------- */

void logic_tick(struct game *s, struct rank_table *rk, const int *delta, const int *press)
{
	if (s->beep > 0)
		s->beep--;

	switch (s->state) {
	case ST_MODE:
		s->menu = wrap(s->menu + delta[0], 2);
		if (press[0]) {
			if (s->menu == 0)
				s->state = ST_LEVEL;
			else
				match_start(s, MODE_2P);
		}
		break;
	case ST_LEVEL:
		s->level = wrap(s->level + delta[0], NUM_LEVELS);
		if (press[0])
			match_start(s, MODE_1P);
		break;
	case ST_COUNTDOWN:
		move_paddle(s, 0, delta[0]);
		if (s->mode == MODE_2P)
			move_paddle(s, 1, delta[1]);
		if (s->countdown % 60 == 0)
			s->beep = 5;
		if (--s->countdown == 0) {
			s->state = ST_PLAYING;
			serve(s, (rand() % 2) ? 1 : -1);   /* 첫 서브는 랜덤으로 한쪽이 */
		}
		break;
	case ST_PLAYING:
		s->frames++;   /* 카운트다운이 끝난 순간부터 시간을 셈 */
		move_paddle(s, 0, delta[0]);
		if (s->mode == MODE_2P)
			move_paddle(s, 1, delta[1]);
		if (s->pause > 0) {
			if (--s->pause == 0)
				serve(s, s->serve_dy);
			break;
		}
		if (s->mode == MODE_1P)
			cpu_update(s);
		if (++s->tick % BALL_TICKS == 0)
			ball_move(s);
		break;
	case ST_NAME:
		s->name[s->name_pos] = 'A' + wrap(s->name[s->name_pos] - 'A' + delta[0], 26);
		if (press[0] && ++s->name_pos == 3) {
			s->rank = rank_insert(rk, s->level, s->name, s->frames);
			s->need_save = 1;
			s->state = ST_RANK;
			s->msg = MSG_FRAMES;
		}
		break;
	case ST_RANK:
	case ST_RESULT:
		if (--s->msg == 0 || press[0]) {
			s->state = ST_MODE;
			s->menu = 0;
		}
		break;
	}
}
