/*
 * interp.h — 공과 패들을 "칸 단위"에서 "부드러운 움직임"으로 바꾸기
 *
 * [한 줄 요약]
 *   게임은 공을 칸에서 칸으로 "뚝뚝" 옮긴다. 모니터에서는 그게 끊겨 보이므로,
 *   칸과 칸 사이를 조금씩 채워 "스르륵" 움직이는 것처럼 보이게 한다.
 *   이렇게 사이를 채우는 것을 보간(interpolation, 줄여서 interp)이라고 부른다.
 *
 * [왜 필요한가]
 *   - 게임 판은 가로 24칸 x 세로 16칸짜리 바둑판(격자)이다. 공은 이 칸 위에만 있을 수 있다.
 *   - 공은 6프레임(약 0.096초)에 한 칸씩 움직인다. 모니터는 1초에 60번 그린다.
 *   - 그대로 그리면 공이 약 6번 그려지는 동안 제자리에 있다가 한 칸 점프한다 → 끊겨 보임.
 *
 * [어떻게 하나]
 *   공이 새 칸으로 가면 "지금 화면에 그리고 있는 위치 → 새 칸"을 0.096초 동안
 *   일정한 속도로 이동시킨다. 그래서 모니터는 매트릭스(LED 판)보다
 *   최대 한 칸(약 0.1초)만큼 늦게, 하지만 같은 길을 따라간다. 앞질러 가는 일은 없다.
 *
 * [중요] 공이 패들에 맞았는지, 점수를 잃었는지는 전부 게임(app/game.c)이 정한다.
 *        여기서는 그 결과를 "예쁘게 그리기"만 한다. 판정에는 절대 관여하지 않는다.
 */
#ifndef INTERP_H
#define INTERP_H

#include "game.h"

/* 화면에 그릴 위치 하나 (fpos = float position, 소수점이 있는 위치)
 * 단위는 "칸"이다. 3.0 이면 3번 칸의 한가운데, 3.5 면 3번 칸과 4번 칸의 딱 중간 */
struct fpos {
	float x, y;
};

/* 보간에 필요한 기억들을 한곳에 모아 둔 상자 */
struct interp {
	int started;            /* 1 이면 게임 상태를 한 번이라도 받아서 준비가 끝남 */

	/* 바로 전에 받은 게임 상태 (이번 상태와 비교해서 "무엇이 바뀌었나"를 알아냄) */
	int last_cell_x, last_cell_y;   /* 공이 있던 칸 */
	int last_dir_x, last_dir_y;     /* 공이 가던 방향 (-1, 0, +1) */
	int last_lives[2];              /* 두 플레이어의 남은 목숨 */
	int last_state;                 /* 게임 단계 (메뉴, 카운트다운, 경기 중 ...) */

	/* 지금 그리고 있는 공의 이동 경로: start → (bounce) → goal */
	struct fpos start, bounce, goal;
	int has_bounce;         /* 1 이면 패들에 맞고 튕기는 중: 패들 면(bounce)을 찍고 돌아옴 */
	float bounce_ratio;     /* 이동 시간 중 start → bounce 구간이 차지하는 비율 (0~1) */
	double move_start_time; /* 이번 이동을 시작한 시각 (초) */
	double move_duration;   /* 이번 이동에 걸리는 시간 (초). 0 이면 이동 없이 바로 goal */

	float paddle_left[2];   /* 화면에 그리는 패들 위치 (패들의 맨 왼쪽 칸, 소수점 있음)
				 * [0] = 1P(아래쪽), [1] = CPU 또는 2P(위쪽) */
	double last_update_time;/* 마지막으로 interp_update 를 부른 시각 (초) */

	/* 이번에 새로 생긴 일 (효과음·화면 효과를 붙일 때 쓰려고 남겨 둠) */
	int event_hit;          /* 패들에 맞음: 0 없음, 1 아래(1P) 패들, 2 위 패들 */
	int event_miss;         /* 점수를 잃음: 0 없음, 1 아래(1P)가 놓침, 2 위가 놓침 */
};

/* 게임에서 새 상태를 받을 때마다 부른다. now = 지금 시각(초) */
void interp_update(struct interp *ip, const struct game *g, double now);

/* now 시각에 화면에 그려야 할 공의 위치를 알려 준다 */
struct fpos interp_ball(const struct interp *ip, double now);

#endif /* INTERP_H */
