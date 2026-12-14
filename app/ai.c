/*
 * ai.c — CPU 판단 2단계(노려 치기)
 *
 * 장치 I/O 도 스레드도 쓰지 않는다.
 *
 * 공통 생각: 패들의 맞은 칸에 따라 공이 나가는 방향이 정해진다 (game.c bounce)
 *   왼쪽 칸 → 왼쪽 45°, 가운데 → 직진, 오른쪽 칸 → 오른쪽 45°
 * 그래서 CPU 는 "어느 칸으로 받을지" 고르는 것으로 공을 보낼 곳을 고른다.
 * 공이 CPU 줄에 들어올 x 가 nx 이면, c 번 칸으로 받으려면 패들 왼쪽 끝이 nx - c 에 있어야 한다.
 */
#include <stdlib.h>
#include "game.h"

#define PADDLE_MAX   (MATRIX_COLS - PADDLE_LEN)   /* 패들 왼쪽 끝 x 의 최댓값 */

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
