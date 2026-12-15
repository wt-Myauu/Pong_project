/*
 * interp.c — 공과 패들을 칸 사이에서 부드럽게 움직이기
 *
 * 개념 설명은 interp.h 맨 위에 있다. 이 파일은 그 내용을 실제로 계산하는 부분이다.
 *
 * 읽는 순서 추천
 *   1. interp_update()  : 새 게임 상태를 받을 때마다 "어디서 어디로 움직일지" 정한다
 *   2. interp_ball()    : 지금 이 순간 공을 어디에 그릴지 계산한다
 *   3. 나머지는 위 두 함수가 쓰는 작은 도우미 함수들이다
 */
#include <math.h>
#include <stdlib.h>
#include "interp.h"

/* 공이 한 칸 가는 데 걸리는 시간(초)
 * = 6프레임(BALL_TICKS) x 16ms(FRAME_MS) = 약 0.096초 */
#define BALL_STEP_SEC  (BALL_TICKS * FRAME_MS / 1000.0)

/* 공이 패들에 "딱 닿았을 때" 공 중심과 패들 줄 사이의 거리 (칸 단위)
 * = 패들 두께 0.6칸의 절반(0.3) + 공 반지름(0.35) */
#define PADDLE_FACE_GAP  0.65f

/* 화면 속 패들이 실제 패들 위치를 따라가는 빠르기 (클수록 빨리 따라붙음) */
#define PADDLE_FOLLOW  30.0f

/* 칸 번호(정수)를 화면용 위치(소수)로 바꾼다. 칸의 한가운데를 가리킨다 */
static struct fpos cell_center(int x, int y)
{
	struct fpos p = { (float)x, (float)y };
	return p;
}

/* a 에서 b 로 가는 길의 progress 지점 (0 = a, 0.5 = 한가운데, 1 = b)
 * 예) a=(0,0), b=(10,0), progress=0.3 → (3,0) */
static struct fpos point_between(struct fpos a, struct fpos b, float progress)
{
	struct fpos p = { a.x + (b.x - a.x) * progress, a.y + (b.y - a.y) * progress };
	return p;
}

/* 두 위치 사이의 직선 거리 (피타고라스 정리) */
static float distance(struct fpos a, struct fpos b)
{
	return sqrtf((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
}

struct fpos interp_ball(const struct interp *ip, double now)
{
	float progress;   /* 이번 이동이 얼마나 진행됐나 (0 = 막 출발, 1 = 도착) */

	/* 움직일 필요가 없으면(서브 직후 등) 그냥 목표 칸에 그림 */
	if (ip->move_duration <= 0.0)
		return ip->goal;

	/* 출발 후 지난 시간 ÷ 전체 이동 시간 = 진행률. 0보다 작거나 1보다 크지 않게 자름 */
	progress = (float)((now - ip->move_start_time) / ip->move_duration);
	if (progress < 0.0f)
		progress = 0.0f;
	if (progress > 1.0f)
		progress = 1.0f;

	/* 그냥 직선 이동이면 start → goal 사이의 progress 지점 */
	if (!ip->has_bounce)
		return point_between(ip->start, ip->goal, progress);

	/* 패들에 맞고 튕기는 중이면 두 구간으로 나눔:
	 *   앞 구간: start → bounce(패들 면)
	 *   뒤 구간: bounce → goal
	 * bounce_ratio 는 전체 시간 중 앞 구간이 차지하는 비율이다 */
	if (progress < ip->bounce_ratio)
		return point_between(ip->start, ip->bounce, progress / ip->bounce_ratio);
	return point_between(ip->bounce, ip->goal,
			     (progress - ip->bounce_ratio) / (1.0f - ip->bounce_ratio));
}

/* 부드럽게 움직이지 않고 그 칸으로 바로 옮김
 * (서브나 경기 시작처럼 공이 순간이동할 때. 이때 미끄러지듯 움직이면 오히려 이상해 보임) */
static void jump_ball_to_cell(struct interp *ip, const struct game *g)
{
	ip->start = ip->bounce = ip->goal = cell_center(g->ball_x, g->ball_y);
	ip->has_bounce = 0;
	ip->move_duration = 0.0;
}

/* 이번 게임 상태를 기억해 둠 (다음 번에 "무엇이 바뀌었나" 비교하려고) */
static void remember_state(struct interp *ip, const struct game *g)
{
	ip->last_cell_x = g->ball_x;
	ip->last_cell_y = g->ball_y;
	ip->last_dir_x = g->dx;
	ip->last_dir_y = g->dy;
	ip->last_lives[0] = g->lives[0];
	ip->last_lives[1] = g->lives[1];
	ip->last_state = g->state;
}

/* 화면 속 패들이 실제 패들 위치를 살짝 늦게 따라가게 함
 * (실제 패들은 칸 단위로 뚝뚝 움직이지만, 화면에서는 미끄러지듯 따라붙는다) */
static void follow_paddles(struct interp *ip, const struct game *g, double now)
{
	/* 지난번 이후 흐른 시간에 맞춰 "남은 거리 중 얼마나 따라갈지" 비율을 정함
	 * 시간이 길게 흘렀으면 많이, 짧게 흘렀으면 조금 따라감 (0~1 사이 값) */
	float step = 1.0f - expf(-(float)(now - ip->last_update_time) * PADDLE_FOLLOW);
	int who;   /* 0 = 1P(아래), 1 = CPU 또는 2P(위) */

	for (who = 0; who < 2; who++) {
		float target = (float)g->paddle[who];   /* 게임 속 실제 패들 위치 */

		if (fabsf(target - ip->paddle_left[who]) > 4.0f)
			ip->paddle_left[who] = target;   /* 경기 시작처럼 크게 바뀌면 바로 옮김 */
		else
			ip->paddle_left[who] += (target - ip->paddle_left[who]) * step;
	}
	ip->last_update_time = now;
}

void interp_update(struct interp *ip, const struct game *g, double now)
{
	/* 이번 호출에서 생긴 일을 새로 적기 위해 먼저 지움 */
	ip->event_hit = 0;
	ip->event_miss = 0;

	/* ---- 처음 한 번: 지금 상태 그대로 화면에 놓고 끝 ---- */
	if (!ip->started) {
		ip->started = 1;
		ip->paddle_left[0] = (float)g->paddle[0];
		ip->paddle_left[1] = (float)g->paddle[1];
		ip->last_update_time = now;
		jump_ball_to_cell(ip, g);
		remember_state(ip, g);
		return;
	}

	/* ---- 점수를 잃었나? 목숨이 줄었으면 놓친 것 ----
	 * (경기를 새로 시작할 때 목숨이 5로 "늘어나는" 건 놓친 게 아니므로 무시) */
	if (g->lives[0] < ip->last_lives[0])
		ip->event_miss = 1;
	if (g->lives[1] < ip->last_lives[1])
		ip->event_miss = 2;

	/* ---- 공이 다른 칸으로 갔나? ---- */
	if (g->ball_x != ip->last_cell_x || g->ball_y != ip->last_cell_y) {
		int jump_x = abs(g->ball_x - ip->last_cell_x);   /* 가로로 몇 칸 움직였나 */
		int jump_y = abs(g->ball_y - ip->last_cell_y);   /* 세로로 몇 칸 움직였나 */

		if (jump_x > 1 || jump_y > 1 || g->state != ip->last_state) {
			/* 한 칸보다 크게 움직였거나 게임 단계가 바뀜 = 서브나 리셋 → 바로 옮김 */
			jump_ball_to_cell(ip, g);
		} else {
			/* 평범하게 한 칸 이동 → 지금 그리던 자리에서 새 칸까지 부드럽게 */
			ip->start = interp_ball(ip, now);
			ip->goal = cell_center(g->ball_x, g->ball_y);
			ip->has_bounce = 0;

			/* 위아래 방향이 뒤집혔는데 점수는 안 잃었다 = 패들에 맞고 튕김.
			 * 그냥 직선으로 이으면 공이 패들 앞에서 꺾여 보이므로,
			 * 패들 면까지 갔다가 돌아오도록 중간 지점(bounce)을 하나 넣는다. */
			if (g->dy != ip->last_dir_y && ip->last_dir_y != 0 && !ip->event_miss) {
				/* 공이 아래로 가고 있었으면 아래 패들, 위로 가고 있었으면 위 패들의 면 */
				float face_y = (ip->last_dir_y > 0) ? BOTTOM_Y - PADDLE_FACE_GAP
								    : TOP_Y + PADDLE_FACE_GAP;
				/* 공이 비스듬히 가던 대로 패들 면까지 갔을 때의 가로 위치 */
				float hit_x = ip->last_cell_x + ip->last_dir_x * fabsf(face_y - (float)ip->last_cell_y);
				float len1, len2;

				/* 경기장 밖으로 나가지 않게 양 끝에서 자름 */
				if (hit_x < 0.0f)
					hit_x = 0.0f;
				if (hit_x > MATRIX_COLS - 1)
					hit_x = MATRIX_COLS - 1;
				ip->bounce.x = hit_x;
				ip->bounce.y = face_y;

				/* 두 구간의 길이에 비례해 시간을 나눔 → 공 속도가 일정해 보임 */
				len1 = distance(ip->start, ip->bounce);
				len2 = distance(ip->bounce, ip->goal);
				ip->bounce_ratio = (len1 + len2 > 0.0f) ? len1 / (len1 + len2) : 0.5f;
				ip->has_bounce = 1;
				ip->event_hit = (ip->last_dir_y > 0) ? 1 : 2;
			}
			ip->move_start_time = now;
			ip->move_duration = BALL_STEP_SEC;
		}
	}

	follow_paddles(ip, g, now);
	remember_state(ip, g);
}
