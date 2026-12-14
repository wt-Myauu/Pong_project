/*
 * ai.c — CPU 판단 2단계(노려 치기)와 3단계(시뮬레이션)
 *
 * 장치 I/O 도 스레드도 쓰지 않는다. 3단계는 ai_thread.c 가 별도 스레드에서 부른다.
 *
 * 공통 생각: 패들의 맞은 칸에 따라 공이 나가는 방향이 정해진다 (game.c bounce)
 *   왼쪽 칸 → 왼쪽 45°, 가운데 → 직진, 오른쪽 칸 → 오른쪽 45°
 * 그래서 CPU 는 "어느 칸으로 받을지" 고르는 것으로 공을 보낼 곳을 고른다.
 * 공이 CPU 줄에 들어올 x 가 nx 이면, c 번 칸으로 받으려면 패들 왼쪽 끝이 nx - c 에 있어야 한다.
 */
#include <stdlib.h>
#include "game.h"

#define PADDLE_MAX   (MATRIX_COLS - PADDLE_LEN)   /* 패들 왼쪽 끝 x 의 최댓값 */
#define RALLY_TURNS  2                            /* 3단계: 사람 쪽으로 몇 번 오갈 때까지 볼지 */

/* 공 (x, y, dx) 를 row 줄까지 한 칸씩 따라갔을 때의 x */
static int land_x(int x, int y, int dx, int row)
{
	int dy = (row > y) ? 1 : -1;

	while (y != row) {
		y += dy;
		step_x(&x, &dx);
	}
	return x;
}

/* CPU 가 고를 수 있는 받는 칸 (후보) */
struct plan {
	int n;           /* 닿을 수 있는 후보 수 */
	int cell[3];     /* 받을 칸 (0 왼쪽, 1 가운데, 2 오른쪽) */
	int center[3];   /* 그 칸으로 받으려면 패들 가운데가 갈 x */
	int x1;          /* 공이 CPU 패들 바로 앞 줄(y = TOP_Y + 1)에 왔을 때의 x: 받은 공은 여기서 출발 */
	int nearest;     /* 닿는 후보가 없을 때 쓸, 가장 가까운 후보의 가운데 x */
};

/* 위로 오는 공을 받을 후보 만들기
 * 가운데 칸(직진)을 맨 앞에 넣어서, 점수가 같으면 가운데 칸을 고르게 함 */
static void make_plan(const struct game *s, struct plan *p)
{
	const struct cpu_level *lv = &CPU_LEVELS[s->level];
	static const int order[3] = { 1, 0, 2 };
	int nx = land_x(s->ball_x, s->ball_y, s->dx, TOP_Y);
	int now = s->paddle[1] + PADDLE_LEN / 2;
	int react = (s->ball_y < lv->react_y) ? s->ball_y : lv->react_y;
	int reach = react * BALL_TICKS / lv->move_ticks;   /* 공이 오기 전까지 움직일 수 있는 칸 수 */
	int best_gap = MATRIX_COLS;
	int i;

	/* 공이 react_y 보다 멀면 CPU 는 그동안 가운데로 가 있음 (game.c cpu_update) */
	if (s->ball_y > lv->react_y) {
		int back = (s->ball_y - lv->react_y) * BALL_TICKS / lv->move_ticks;
		int mid = MATRIX_COLS / 2;

		if (now < mid)
			now = (now + back < mid) ? now + back : mid;
		else
			now = (now - back > mid) ? now - back : mid;
	}

	p->n = 0;
	p->x1 = land_x(s->ball_x, s->ball_y, s->dx, TOP_Y + 1);
	p->nearest = nx;

	for (i = 0; i < 3; i++) {
		int left = nx - order[i];
		int center = left + PADDLE_LEN / 2;
		int gap = abs(center - now);

		if (left < 0 || left > PADDLE_MAX)
			continue;
		if (gap < best_gap) {
			best_gap = gap;
			p->nearest = center;
		}
		if (gap > reach)
			continue;
		p->cell[p->n] = order[i];
		p->center[p->n] = center;
		p->n++;
	}
}

/* 2단계: 받아친 공이 사람 줄에 닿을 곳이 사람 패들 가운데에서 가장 먼 후보 */
int ai_aim(const struct game *s)
{
	struct plan p;
	int human = s->paddle[0] + PADDLE_LEN / 2;
	int best = -1, best_dist = -1;
	int i;

	make_plan(s, &p);
	if (p.n == 0)
		return p.nearest;

	for (i = 0; i < p.n; i++) {
		int x = p.x1, dx = p.cell[i] - 1;
		int dist;

		step_x(&x, &dx);   /* 받은 직후 한 칸 (game.c paddle_check 와 같음) */
		dist = abs(land_x(x, TOP_Y + 2, dx, BOTTOM_Y) - human);
		if (dist > best_dist) {
			best_dist = dist;
			best = i;
		}
	}
	return p.center[best];
}

/* 패들을 target(왼쪽 끝 x) 쪽으로 최대 step 칸 움직임 */
static int move_to(int paddle, int target, int step)
{
	if (target > paddle)
		paddle = (paddle + step < target) ? paddle + step : target;
	else
		paddle = (paddle - step > target) ? paddle - step : target;
	if (paddle < 0)
		paddle = 0;
	if (paddle > PADDLE_MAX)
		paddle = PADDLE_MAX;
	return paddle;
}

/* 패들 줄 판정: game.c paddle_check 와 같은 규칙
 * 공이 패들 줄에 들어갈 칸이나 지금 칸이 패들에 닿으면 맞은 칸(0~2), 놓치면 -1 */
static int hit_cell(int x, int dx, int paddle)
{
	int nx = x, ndx = dx;
	int cell;

	step_x(&nx, &ndx);
	cell = nx - paddle;
	if (cell < 0 || cell >= PADDLE_LEN)
		cell = x - paddle;
	return (cell >= 0 && cell < PADDLE_LEN) ? cell : -1;
}

/* 3단계 시뮬레이션 한 판: CPU 가 cell 칸으로 받은 뒤의 랠리를 공 한 칸 단위로 진행
 * 반환: 2 = 사람이 놓침(CPU 득점), 0 = CPU 가 놓침, 1 = 끝까지 승부 안 남 */
static int rally(const struct game *s, int x1, int cell, int cpu_center, unsigned *seed)
{
	const struct cpu_level *lv = &CPU_LEVELS[s->level];
	int bx = x1, by = TOP_Y + 2, bdx = cell - 1;
	int human = s->paddle[0];
	int cpu = cpu_center - PADDLE_LEN / 2;
	int credit = 0;   /* CPU 가 움직일 수 있게 쌓인 프레임 (move_ticks 마다 한 칸) */
	int turn, t, c;

	step_x(&bx, &bdx);   /* CPU 가 받은 직후 한 칸 */

	for (turn = 0; turn < RALLY_TURNS; turn++) {
		/* ---- 사람 차례: 반응 지연, 속도, 예측 오차, 노리는 칸을 무작위로 가정 ---- */
		int react = rand_r(seed) % 5;            /* 공이 몇 칸 온 뒤에 움직이기 시작 */
		int speed = 1 + rand_r(seed) % 2;        /* 공 한 칸 동안 움직이는 칸 수 */
		int aim = rand_r(seed) % 3;              /* 받으려는 칸 */
		int err = rand_r(seed) % 3 - 1;          /* 예측 오차 */
		int target = land_x(bx, by, bdx, BOTTOM_Y) - aim + err;
		int cpu_err = 0, cpu_target;

		for (t = 0; ; t++) {
			if (t >= react)
				human = move_to(human, target, speed);
			/* 공이 사람 쪽으로 가는 동안 CPU 는 가운데로 돌아감 */
			for (credit += BALL_TICKS; credit >= lv->move_ticks; credit -= lv->move_ticks)
				cpu = move_to(cpu, MATRIX_COLS / 2 - PADDLE_LEN / 2, 1);
			if (by == BOTTOM_Y - 1)
				break;
			by++;
			step_x(&bx, &bdx);
		}
		c = hit_cell(bx, bdx, human);
		if (c < 0)
			return 2;
		bdx = c - 1;
		by = BOTTOM_Y - 2;
		step_x(&bx, &bdx);

		/* ---- CPU 차례: 1단계 방식 + 난이도 제한 (game.c cpu_update 와 같음) ---- */
		if (rand_r(seed) % 100 < lv->miss_pct)
			cpu_err = (rand_r(seed) % 2) ? 2 : -2;
		cpu_target = land_x(bx, by, bdx, TOP_Y) + cpu_err;

		for (;;) {
			int goal = (by <= lv->react_y) ? cpu_target : MATRIX_COLS / 2;

			for (credit += BALL_TICKS; credit >= lv->move_ticks; credit -= lv->move_ticks)
				cpu = move_to(cpu, goal - PADDLE_LEN / 2, 1);
			if (by == TOP_Y + 1)
				break;
			by--;
			step_x(&bx, &bdx);
		}
		c = hit_cell(bx, bdx, cpu);
		if (c < 0)
			return 0;
		bdx = c - 1;
		by = TOP_Y + 2;
		step_x(&bx, &bdx);
	}
	return 1;
}

/* 3단계: 후보마다 sims 번 시뮬레이션해 점수 합이 가장 큰 후보 */
int ai_search(const struct game *s, unsigned *seed)
{
	const struct cpu_level *lv = &CPU_LEVELS[s->level];
	struct plan p;
	long best_score = -1;
	int best = 0;
	int i, k;

	make_plan(s, &p);
	if (p.n == 0)
		return p.nearest;

	for (i = 0; i < p.n; i++) {
		long score = 0;

		for (k = 0; k < lv->sims; k++)
			score += rally(s, p.x1, p.cell[i], p.center[i], seed);
		if (score > best_score) {
			best_score = score;
			best = i;
		}
	}
	return p.center[best];
}
