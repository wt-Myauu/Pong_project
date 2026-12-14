/*
 * interp.c — 공과 패들을 칸 사이에서 부드럽게 움직이기
 */
#include <math.h>
#include <stdlib.h>
#include "interp.h"

/* 공이 한 칸 가는 시간 = 6프레임 x 16ms = 약 0.096초 */
#define BALL_STEP_SEC  (BALL_TICKS * FRAME_MS / 1000.0)

/* 공 중심이 패들 면에 닿을 때, 패들 줄에서 떨어진 거리 (칸 단위)
 * 패들 높이 0.6칸의 절반(0.3) + 공 반지름(0.35) */
#define CONTACT        0.65f

/* 패들이 목표를 따라가는 빠르기 (클수록 빠름) */
#define PADDLE_FOLLOW  30.0f

static struct fpos at(int x, int y)
{
	struct fpos p = { (float)x, (float)y };
	return p;
}

static struct fpos lerp(struct fpos a, struct fpos b, float t)
{
	struct fpos p = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
	return p;
}

static float dist(struct fpos a, struct fpos b)
{
	return sqrtf((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
}

struct fpos interp_ball(const struct interp *ip, double now)
{
	float t;

	if (ip->dur <= 0.0)
		return ip->to;
	t = (float)((now - ip->t0) / ip->dur);
	if (t < 0.0f)
		t = 0.0f;
	if (t > 1.0f)
		t = 1.0f;
	if (!ip->has_mid)
		return lerp(ip->from, ip->to, t);
	if (t < ip->split)
		return lerp(ip->from, ip->mid, t / ip->split);
	return lerp(ip->mid, ip->to, (t - ip->split) / (1.0f - ip->split));
}

/* 보간 없이 바로 그 칸으로 (서브, 경기 시작처럼 공이 순간 이동할 때) */
static void snap_ball(struct interp *ip, const struct game *g)
{
	ip->from = ip->mid = ip->to = at(g->ball_x, g->ball_y);
	ip->has_mid = 0;
	ip->dur = 0.0;
}

static void remember(struct interp *ip, const struct game *g)
{
	ip->gx = g->ball_x;
	ip->gy = g->ball_y;
	ip->gdx = g->dx;
	ip->gdy = g->dy;
	ip->lives[0] = g->lives[0];
	ip->lives[1] = g->lives[1];
	ip->state = g->state;
}

static void follow_paddles(struct interp *ip, const struct game *g, double now)
{
	float k = 1.0f - expf(-(float)(now - ip->last_now) * PADDLE_FOLLOW);
	int p;

	for (p = 0; p < 2; p++) {
		float target = (float)g->paddle[p];

		if (fabsf(target - ip->paddle[p]) > 4.0f)
			ip->paddle[p] = target;   /* 경기 시작처럼 크게 바뀌면 바로 */
		else
			ip->paddle[p] += (target - ip->paddle[p]) * k;
	}
	ip->last_now = now;
}

void interp_update(struct interp *ip, const struct game *g, double now)
{
	ip->ev_hit = 0;
	ip->ev_miss = 0;

	if (!ip->init) {
		ip->init = 1;
		ip->paddle[0] = (float)g->paddle[0];
		ip->paddle[1] = (float)g->paddle[1];
		ip->last_now = now;
		snap_ball(ip, g);
		remember(ip, g);
		return;
	}

	/* 실점: 목숨이 줄었으면 (경기 시작 때 5로 늘어나는 건 무시) */
	if (g->lives[0] < ip->lives[0])
		ip->ev_miss = 1;
	if (g->lives[1] < ip->lives[1])
		ip->ev_miss = 2;

	if (g->ball_x != ip->gx || g->ball_y != ip->gy) {
		int jx = abs(g->ball_x - ip->gx);
		int jy = abs(g->ball_y - ip->gy);

		if (jx > 1 || jy > 1 || g->state != ip->state) {
			snap_ball(ip, g);   /* 한 칸보다 크게 움직였으면 서브나 리셋 */
		} else {
			ip->from = interp_ball(ip, now);   /* 지금 그리던 자리에서 이어서 */
			ip->to = at(g->ball_x, g->ball_y);
			ip->has_mid = 0;

			/* 위아래 방향이 바뀌었고 목숨이 그대로면 패들에 맞은 것:
			 * 패들 면까지 갔다가 돌아오도록 중간점을 하나 넣는다 */
			if (g->dy != ip->gdy && ip->gdy != 0 && !ip->ev_miss) {
				float py = (ip->gdy > 0) ? BOTTOM_Y - CONTACT : TOP_Y + CONTACT;
				float mx = ip->gx + ip->gdx * fabsf(py - (float)ip->gy);
				float d1, d2;

				if (mx < 0.0f)
					mx = 0.0f;
				if (mx > MATRIX_COLS - 1)
					mx = MATRIX_COLS - 1;
				ip->mid.x = mx;
				ip->mid.y = py;
				d1 = dist(ip->from, ip->mid);
				d2 = dist(ip->mid, ip->to);
				ip->split = (d1 + d2 > 0.0f) ? d1 / (d1 + d2) : 0.5f;
				ip->has_mid = 1;
				ip->ev_hit = (ip->gdy > 0) ? 1 : 2;
			}
			ip->t0 = now;
			ip->dur = BALL_STEP_SEC;
		}
	}

	follow_paddles(ip, g, now);
	remember(ip, g);
}
