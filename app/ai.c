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
	int land = land_x(s->ball_x, s->ball_y, s->dx, TOP_Y);   /* 공이 CPU 줄에 들어올 x */
	int cpu_now = s->paddle[1] + PADDLE_LEN / 2;              /* CPU 패들 가운데 x */
	int react, rows_left, frames_left, reach;
	int best_gap = MATRIX_COLS;
	int i;

	/* CPU 가 움직일 수 있는 칸 수 (reach) 구하기
	 *   공이 react_y 줄에 오면 CPU 가 움직이기 시작함 → 그때부터 공이 CPU 줄까지 남은 줄 수 = react_y
	 *   (공이 이미 react_y 안쪽이면 지금 y 가 남은 줄 수)
	 *   공 한 줄 = BALL_TICKS 프레임, 패들 한 칸 = move_ticks 프레임 */
	react = lv->react_y;
	if (s->ball_y < react)
		react = s->ball_y;
	rows_left = react;
	frames_left = rows_left * BALL_TICKS;       /* 공이 올 때까지 남은 프레임 */
	reach = frames_left / lv->move_ticks;       /* 그동안 패들이 갈 수 있는 칸 수 */

	/* 공이 react_y 보다 멀면 CPU 는 그동안 가운데로 가 있음 (game.c cpu_update) */
	if (s->ball_y > lv->react_y) {
		int far_rows = s->ball_y - lv->react_y;       /* 반응하기 전까지 공이 지나갈 줄 수 */
		int far_frames = far_rows * BALL_TICKS;
		int back = far_frames / lv->move_ticks;       /* 그동안 가운데로 돌아갈 수 있는 칸 수 */
		int mid = MATRIX_COLS / 2;

		if (cpu_now < mid) {
			cpu_now += back;          /* 오른쪽으로 돌아가되 */
			if (cpu_now > mid)
				cpu_now = mid;        /* 가운데를 넘지 않음 */
		} else {
			cpu_now -= back;          /* 왼쪽으로 돌아가되 */
			if (cpu_now < mid)
				cpu_now = mid;        /* 가운데를 넘지 않음 */
		}
	}

	p->n = 0;
	p->x1 = land_x(s->ball_x, s->ball_y, s->dx, TOP_Y + 1);
	p->nearest = land;

	for (i = 0; i < 3; i++) {
		int cell = order[i];                      /* 이번에 볼 받는 칸 */
		int left = land - cell;                   /* cell 칸으로 받으려면 패들 왼쪽 끝이 갈 x */
		int center = left + PADDLE_LEN / 2;       /* 그때 패들 가운데 x */
		int gap = abs(center - cpu_now);          /* 거기까지 움직여야 할 칸 수 */

		if (left < 0 || left > PADDLE_MAX)
			continue;   /* 패들이 경기장 밖으로 나가야 하는 칸은 못 씀 */
		if (gap < best_gap) {
			best_gap = gap;
			p->nearest = center;
		}
		if (gap > reach)
			continue;   /* 시간 안에 못 가는 칸 */
		p->cell[p->n] = cell;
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
		int x = p.x1;
		int dx = p.cell[i] - 1;   /* 맞은 칸 → 나가는 방향 (game.c bounce) */
		int land, dist;

		step_x(&x, &dx);   /* 받은 직후 한 칸 (game.c paddle_check 와 같음) */
		land = land_x(x, TOP_Y + 2, dx, BOTTOM_Y);   /* 사람 줄에 닿을 x */
		dist = abs(land - human);                    /* 사람 패들 가운데에서 떨어진 칸 수 */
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
	if (target > paddle) {
		paddle += step;           /* 오른쪽으로 가되 */
		if (paddle > target)
			paddle = target;      /* 목표를 지나치지 않음 */
	} else {
		paddle -= step;           /* 왼쪽으로 가되 */
		if (paddle < target)
			paddle = target;      /* 목표를 지나치지 않음 */
	}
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
	int next_x = x, next_dx = dx;   /* 공이 다음에 갈 칸 */
	int cell, hit;

	step_x(&next_x, &next_dx);
	cell = next_x - paddle;
	if (cell < 0 || cell >= PADDLE_LEN)
		cell = x - paddle;   /* 패들 모서리에 스친 공도 맞은 걸로 */
	hit = (cell >= 0 && cell < PADDLE_LEN);
	if (!hit)
		return -1;
	return cell;
}

/* 3단계 시뮬레이션 한 판: CPU 가 cell 칸으로 받은 뒤의 랠리를 공 한 칸 단위로 진행
 * 반환: 2 = 사람이 놓침(CPU 득점), 0 = CPU 가 놓침, 1 = 끝까지 승부 안 남 */
static int rally(const struct game *s, int x1, int cell, int cpu_center, unsigned *seed)
{
	const struct cpu_level *lv = &CPU_LEVELS[s->level];
	int ball_x = x1, ball_y = TOP_Y + 2;
	int ball_dx = cell - 1;                             /* 맞은 칸 → 나가는 방향 */
	int human = s->paddle[0];                           /* 사람 패들 왼쪽 끝 x */
	int cpu = cpu_center - PADDLE_LEN / 2;              /* CPU 패들 왼쪽 끝 x */
	int cpu_home = MATRIX_COLS / 2 - PADDLE_LEN / 2;    /* CPU 패들이 가운데 있을 때 왼쪽 끝 x */
	int credit = 0;   /* CPU 가 움직일 수 있게 쌓인 프레임 (move_ticks 마다 한 칸) */
	int turn, t, c;

	step_x(&ball_x, &ball_dx);   /* CPU 가 받은 직후 한 칸 */

	for (turn = 0; turn < RALLY_TURNS; turn++) {
		/* ---- 사람 차례: 반응 지연, 속도, 예측 오차, 노리는 칸을 무작위로 가정 ---- */
		/* (아래 4줄은 rand_r 을 부르는 순서가 결과에 영향을 주므로 순서를 바꾸지 않는다) */
		int react = rand_r(seed) % 5;            /* 0 ~ 4: 공이 몇 칸 온 뒤에 움직이기 시작 */
		int speed = 1 + rand_r(seed) % 2;        /* 1 ~ 2: 공 한 칸 동안 움직이는 칸 수 */
		int aim = rand_r(seed) % 3;              /* 0 ~ 2: 받으려는 칸 */
		int err = rand_r(seed) % 3 - 1;          /* -1 ~ +1: 예측 오차 */
		int land = land_x(ball_x, ball_y, ball_dx, BOTTOM_Y);   /* 공이 사람 줄에 닿을 x */
		int target = land - aim + err;           /* 사람 패들 왼쪽 끝이 갈 x */
		int cpu_err = 0, cpu_target;

		/* 공이 사람 패들 앞 줄에 올 때까지 한 줄씩 진행 */
		for (t = 0; ; t++) {
			if (t >= react)
				human = move_to(human, target, speed);
			/* 공이 한 줄 가는 동안 BALL_TICKS 프레임이 쌓이고,
			 * move_ticks 프레임이 모일 때마다 CPU 가 가운데 쪽으로 한 칸 */
			credit += BALL_TICKS;
			while (credit >= lv->move_ticks) {
				credit -= lv->move_ticks;
				cpu = move_to(cpu, cpu_home, 1);
			}
			if (ball_y == BOTTOM_Y - 1)
				break;
			ball_y++;
			step_x(&ball_x, &ball_dx);
		}
		c = hit_cell(ball_x, ball_dx, human);
		if (c < 0)
			return 2;
		ball_dx = c - 1;
		ball_y = BOTTOM_Y - 2;
		step_x(&ball_x, &ball_dx);

		/* ---- CPU 차례: 1단계 방식 + 난이도 제한 (game.c cpu_update 와 같음) ---- */
		if (rand_r(seed) % 100 < lv->miss_pct) {   /* 0 ~ 99 주사위로 빗나갈지 정함 */
			int go_right = rand_r(seed) % 2;

			cpu_err = go_right ? 2 : -2;
		}
		cpu_target = land_x(ball_x, ball_y, ball_dx, TOP_Y) + cpu_err;

		/* 공이 CPU 패들 앞 줄에 올 때까지 한 줄씩 진행 */
		for (;;) {
			int ball_near = (ball_y <= lv->react_y);
			int goal = ball_near ? cpu_target : MATRIX_COLS / 2;   /* 패들 가운데가 갈 x */

			credit += BALL_TICKS;
			while (credit >= lv->move_ticks) {
				credit -= lv->move_ticks;
				cpu = move_to(cpu, goal - PADDLE_LEN / 2, 1);
			}
			if (ball_y == TOP_Y + 1)
				break;
			ball_y--;
			step_x(&ball_x, &ball_dx);
		}
		c = hit_cell(ball_x, ball_dx, cpu);
		if (c < 0)
			return 0;
		ball_dx = c - 1;
		ball_y = TOP_Y + 2;
		step_x(&ball_x, &ball_dx);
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
