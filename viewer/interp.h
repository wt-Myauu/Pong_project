/*
 * interp.h — 격자(24x16) 위치를 화면용 실수 위치로 부드럽게 바꾸기
 *
 * 판정은 game.c 의 격자 좌표 하나뿐이다. 여기서는 그 좌표를 따라가며 그리기만 한다.
 * 공은 6프레임(약 96ms)마다 한 칸 움직이므로, 칸이 바뀔 때마다
 * "지금 그리고 있는 위치 → 새 칸"을 96ms 동안 일정한 속도로 이동시킨다.
 * 그래서 화면은 매트릭스보다 최대 한 칸(약 0.1초) 늦게 따라간다.
 */
#ifndef INTERP_H
#define INTERP_H

#include "game.h"

struct fpos {
	float x, y;   /* 격자 좌표 (칸 중심 = 정수) */
};

struct interp {
	int init;
	int gx, gy, gdx, gdy;   /* 마지막으로 본 공의 격자 위치와 방향 */
	int lives[2];
	int state;
	struct fpos from, mid, to;
	int has_mid;            /* 패들에 맞고 튕기면 패들 면을 찍고 돌아오는 두 구간 */
	float split;            /* 전체 시간 중 첫 구간 비율 */
	double t0, dur;
	float paddle[2];        /* 화면에 그리는 패들 위치 (맨 왼쪽 칸, 실수) */
	double last_now;
	/* 이번 update 에서 생긴 일 (효과용, 4단계에서 사용) */
	int ev_hit;             /* 패들에 맞음: 0 없음, 1 아래(1P), 2 위 */
	int ev_miss;            /* 실점: 0 없음, 1 아래(1P), 2 위 */
};

/* 새 스냅숏을 받을 때마다 호출 (now = 초 단위 시각) */
void interp_update(struct interp *ip, const struct game *g, double now);

/* now 시각에 그릴 공 위치 */
struct fpos interp_ball(const struct interp *ip, double now);

#endif /* INTERP_H */
