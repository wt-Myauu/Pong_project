/*
 * render.c — 경기장, 패들, 공, 정보 패널, 메뉴 화면 그리기
 *
 * 화면 글자는 영어로 쓴다 (raylib 기본 글꼴에 한글이 없음).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "raylib.h"
#include "rank.h"
#include "render.h"

/* ---------- 색 ---------- */
static const Color BG_TOP    = { 12, 16, 36, 255 };
static const Color BG_BOTTOM = { 4, 6, 16, 255 };
static const Color LED_OFF   = { 48, 14, 20, 255 };   /* 꺼진 788BS LED 느낌 */
static const Color FRAME_COL = { 70, 90, 140, 255 };
static const Color P1_COL    = { 0, 210, 255, 255 };  /* 아래: 1P */
static const Color CPU_COL   = { 255, 130, 40, 255 }; /* 위: CPU */
static const Color P2_COL    = { 255, 70, 200, 255 }; /* 위: 2P */
static const Color BALL_COL  = { 255, 244, 190, 255 };
static const Color TEXT_DIM  = { 140, 150, 180, 255 };

/* ---------- 화면 방향과 경기장 크기 ---------- */

static int swap_xy = 1;          /* 1 이면 로직의 x(24칸)가 화면 세로 방향 */
static int flip_u = 1;           /* 화면 가로를 뒤집음 */
static int flip_v = 0;           /* 화면 세로를 뒤집음 */
static int disp_w = MATRIX_ROWS; /* 화면에 보이는 경기장 칸 수 (가로, 세로) */
static int disp_h = MATRIX_COLS;
static float cell = 40.0f;       /* 한 칸의 화면 크기(px) */
static float field_x, field_y;   /* 경기장 왼쪽 위 화면 좌표 */

static void layout(void)
{
	disp_w = swap_xy ? MATRIX_ROWS : MATRIX_COLS;
	disp_h = swap_xy ? MATRIX_COLS : MATRIX_ROWS;
	cell = 960.0f / disp_h;                    /* 위아래 여백 60px 씩 */
	field_x = (VIEW_W - disp_w * cell) / 2.0f;
	field_y = (VIEW_H - disp_h * cell) / 2.0f;
}

int render_set_orient(const char *code)
{
	const char *corners[4] = { "TL", "TR", "BL", "BR" };
	int i;

	if (!code || strlen(code) != 4 || code[2] != '-' || (code[3] != 'h' && code[3] != 'v'))
		return 0;
	for (i = 0; i < 4; i++)
		if (strncmp(code, corners[i], 2) == 0)
			break;
	if (i == 4)
		return 0;
	swap_xy = (code[3] == 'v');
	flip_u = (i == 1 || i == 3);   /* 오른쪽 모서리 */
	flip_v = (i == 2 || i == 3);   /* 아래쪽 모서리 */
	layout();
	return 1;
}

/* 로직 격자 좌표(실수, 칸 중심 = 정수) → 화면 격자 좌표 */
static void to_disp(float gx, float gy, float *u, float *v)
{
	float a = swap_xy ? gy : gx;
	float b = swap_xy ? gx : gy;

	*u = flip_u ? (disp_w - 1) - a : a;
	*v = flip_v ? (disp_h - 1) - b : b;
}

/* 로직 격자 좌표 → 화면 픽셀 좌표 (칸 중심) */
static Vector2 to_screen(float gx, float gy)
{
	float u, v;
	Vector2 p;

	to_disp(gx, gy, &u, &v);
	p.x = field_x + (u + 0.5f) * cell;
	p.y = field_y + (v + 0.5f) * cell;
	return p;
}

/* 로직 격자의 사각형(x0~x1, y0~y1) → 화면 사각형 (방향이 바뀌어도 축에 나란함) */
static Rectangle to_screen_rect(float x0, float x1, float y0, float y1)
{
	Vector2 a = to_screen(x0, y0), b = to_screen(x1, y1);
	Rectangle r;

	r.x = fminf(a.x, b.x);
	r.y = fminf(a.y, b.y);
	r.width = fabsf(b.x - a.x);
	r.height = fabsf(b.y - a.y);
	return r;
}

static Color top_color(const struct game *g)
{
	return (g->mode == MODE_1P) ? CPU_COL : P2_COL;
}

/* 가운데 정렬 글자 */
static void text_center(const char *s, int cx, int y, int size, Color c)
{
	DrawText(s, cx - MeasureText(s, size) / 2, y, size, c);
}

static void format_time(int frames, char *buf, size_t len)
{
	int t = frames * FRAME_MS / 100;   /* 0.1초 단위 */

	snprintf(buf, len, "%02d:%02d.%d", t / 600, t / 10 % 60, t % 10);
}

/* ---------- 경기장 ---------- */

static void draw_field(void)
{
	Rectangle box = { field_x - 12, field_y - 12, disp_w * cell + 24, disp_h * cell + 24 };
	int x, y;
	float t;

	DrawRectangleRounded(box, 0.03f, 8, (Color){ 8, 8, 14, 255 });
	DrawRectangleRoundedLinesEx(box, 0.03f, 8, 3.0f, FRAME_COL);

	/* 매트릭스와 같은 칸에 꺼진 LED 를 깔아 둠 */
	for (y = 0; y < MATRIX_ROWS; y++)
		for (x = 0; x < MATRIX_COLS; x++)
			DrawCircleV(to_screen((float)x, (float)y), cell * 0.30f, LED_OFF);

	/* 가운데 점선: 로직의 y = 7.5 (위아래 진영 경계) 를 따라 짧은 선을 띄엄띄엄 */
	for (t = -0.5f; t + 0.5f <= MATRIX_COLS - 0.5f; t += 2.0f / 3.0f) {
		Vector2 p = to_screen(t + 1.0f / 6.0f, MATRIX_ROWS / 2 - 0.5f);
		Vector2 q = to_screen(t + 0.5f, MATRIX_ROWS / 2 - 0.5f);

		DrawLineEx(p, q, 4.0f, (Color){ 90, 100, 140, 120 });
	}
}

static void draw_paddle(float left, int row, Color c)
{
	/* 패들: 로직 x 로 3칸(칸 경계 -0.5 ~ +2.5), 줄 두께 0.6칸 */
	Rectangle r = to_screen_rect(left - 0.4f, left + PADDLE_LEN - 0.6f, row - 0.3f, row + 0.3f);
	Rectangle glow = { r.x - 8, r.y - 8, r.width + 16, r.height + 16 };

	DrawRectangleRounded(glow, 0.8f, 8, Fade(c, 0.18f));
	DrawRectangleRounded(r, 0.8f, 8, c);
}

static void draw_ball(struct fpos p)
{
	Vector2 v = to_screen(p.x, p.y);

	DrawCircleV(v, cell * 0.75f, Fade(BALL_COL, 0.08f));
	DrawCircleV(v, cell * 0.52f, Fade(BALL_COL, 0.18f));
	DrawCircleV(v, cell * 0.35f, BALL_COL);
}

/* ---------- 양옆 정보 패널 ---------- */

static void draw_lives(int cx, int y, int lives, Color c)
{
	int i;

	for (i = 0; i < LIVES_MAX; i++) {
		Vector2 v = { (float)(cx - 80 + i * 40), (float)y };

		if (i < lives)
			DrawCircleV(v, 14, c);
		else
			DrawCircleLinesV(v, 14, Fade(c, 0.5f));
	}
}

/* 플레이어 한 명의 이름과 목숨 */
static void draw_player(int cx, int y, const char *label, int lives, Color c)
{
	text_center(label, cx, y, 56, c);
	draw_lives(cx, y + 100, lives, c);
}

/* 모드, 난이도, 시간 */
static void draw_info(const struct game *g, int cx, int y)
{
	char t[16];

	text_center("MODE", cx, y, 28, TEXT_DIM);
	text_center(g->mode == MODE_1P ? "1P VS CPU" : "1P VS 2P", cx, y + 38, 32, RAYWHITE);
	if (g->mode == MODE_1P) {
		text_center("LEVEL", cx, y + 110, 28, TEXT_DIM);
		text_center(LEVEL_NAMES[g->level], cx, y + 148, 36, CPU_COL);
	}
	format_time(g->frames, t, sizeof(t));
	text_center("TIME", cx, y + 230, 28, TEXT_DIM);
	text_center(t, cx, y + 268, 40, RAYWHITE);
}

static void draw_side_panels(const struct game *g)
{
	const char *top_name = (g->mode == MODE_1P) ? "CPU" : "2P";
	const char *me_name = (g->mode == MODE_1P) ? "YOU" : "1P";
	Vector2 me = to_screen(MATRIX_COLS / 2, BOTTOM_Y);   /* 1P 패들 줄이 화면 어디에 있는지 */
	int lx = (int)(field_x / 2);                         /* 왼쪽 패널 가운데 */
	int rx = (int)(VIEW_W - field_x / 2);                /* 오른쪽 패널 가운데 */

	if (swap_xy) {
		/* 세로 화면: 패들이 왼쪽·오른쪽 끝에 있으니 각자 자기 쪽 패널에 */
		int me_x = (me.x < VIEW_W / 2) ? lx : rx;
		int top_x = (me_x == lx) ? rx : lx;

		draw_player(me_x, 120, me_name, g->lives[0], P1_COL);
		draw_player(top_x, 120, top_name, g->lives[1], top_color(g));
		draw_info(g, lx, 560);
	} else {
		/* 가로 화면: 왼쪽 패널 위아래에 두 플레이어, 오른쪽 패널에 정보 */
		int me_y = (me.y > VIEW_H / 2) ? VIEW_H - 260 : 80;
		int top_y = (me_y == 80) ? VIEW_H - 260 : 80;

		draw_player(lx, me_y, me_name, g->lives[0], P1_COL);
		draw_player(lx, top_y, top_name, g->lives[1], top_color(g));
		draw_info(g, rx, 80);
	}
}

/* ---------- 경기 화면 ---------- */

static void draw_match(const struct game *g, const struct interp *ip, double now)
{
	draw_field();
	draw_paddle(ip->paddle[1], TOP_Y, top_color(g));
	draw_paddle(ip->paddle[0], BOTTOM_Y, P1_COL);
	draw_ball(interp_ball(ip, now));
	draw_side_panels(g);

	if (g->state == ST_COUNTDOWN) {
		char n[12];
		float phase = (g->countdown % 60) / 60.0f;   /* 1 → 0 으로 줄어듦 */
		int size = 160 + (int)(phase * 80);

		snprintf(n, sizeof(n), "%d", (g->countdown - 1) / 60 + 1);
		text_center(n, VIEW_W / 2, VIEW_H / 2 - size / 2, size, Fade(RAYWHITE, 0.4f + 0.6f * phase));
	}
}

/* ---------- 메뉴·결과 화면 ---------- */

static void draw_choice(const char *label, int cx, int y, int selected, Color c)
{
	int w = MeasureText(label, 64) + 80;
	Rectangle r = { (float)(cx - w / 2), (float)(y - 20), (float)w, 104 };

	if (selected) {
		DrawRectangleRounded(r, 0.3f, 8, Fade(c, 0.2f));
		DrawRectangleRoundedLinesEx(r, 0.3f, 8, 4.0f, c);
	}
	text_center(label, cx, y, 64, selected ? c : TEXT_DIM);
}

static void draw_menu(const struct game *g, double now)
{
	char t[16], buf[64];
	int i, blink = ((int)(now * 2.0)) % 2;

	format_time(g->frames, t, sizeof(t));

	switch (g->state) {
	case ST_MODE:
		text_center("PONG ARENA", VIEW_W / 2, 220, 120, RAYWHITE);
		draw_choice("1P  VS CPU", VIEW_W / 2 - 320, 560, g->menu == 0, CPU_COL);
		draw_choice("1P  VS 2P", VIEW_W / 2 + 320, 560, g->menu == 1, P2_COL);
		text_center("TURN THE KNOB, PRESS TO SELECT", VIEW_W / 2, 860, 32, TEXT_DIM);
		break;
	case ST_LEVEL:
		text_center("SELECT LEVEL", VIEW_W / 2, 220, 96, RAYWHITE);
		for (i = 0; i < NUM_LEVELS; i++)
			draw_choice(LEVEL_NAMES[i], VIEW_W / 2 + (i - 1) * 480, 560, g->level == i, CPU_COL);
		break;
	case ST_NAME:
		text_center("YOU WIN!", VIEW_W / 2, 180, 120, P1_COL);
		snprintf(buf, sizeof(buf), "CLEAR TIME  %s", t);
		text_center(buf, VIEW_W / 2, 360, 56, RAYWHITE);
		text_center("ENTER YOUR NAME", VIEW_W / 2, 520, 40, TEXT_DIM);
		for (i = 0; i < 3; i++) {
			char c[2] = { g->name[i], '\0' };
			int x = VIEW_W / 2 + (i - 1) * 140;

			if (i > g->name_pos)
				c[0] = '_';
			text_center(c, x, 600, 120, i == g->name_pos ? P1_COL : RAYWHITE);
			if (i == g->name_pos && blink)
				DrawRectangle(x - 45, 740, 90, 8, P1_COL);
		}
		break;
	case ST_RANK:
		text_center(LEVEL_NAMES[g->level], VIEW_W / 2, 200, 64, CPU_COL);
		snprintf(buf, sizeof(buf), "%s   %s", g->name, t);
		text_center(buf, VIEW_W / 2, 360, 72, RAYWHITE);
		if (g->rank)
			snprintf(buf, sizeof(buf), "RANK  %d", g->rank);
		else
			snprintf(buf, sizeof(buf), "NO RANK");
		text_center(buf, VIEW_W / 2, 520, 140, g->rank == 1 ? GOLD : P1_COL);
		break;
	default:   /* ST_RESULT */
		if (g->mode == MODE_1P)
			text_center("CPU WINS", VIEW_W / 2, 360, 140, CPU_COL);
		else
			text_center(g->winner == 0 ? "1P WINS!" : "2P WINS!", VIEW_W / 2, 360, 140,
				    g->winner == 0 ? P1_COL : P2_COL);
		snprintf(buf, sizeof(buf), "TIME  %s", t);
		text_center(buf, VIEW_W / 2, 580, 56, RAYWHITE);
		break;
	}
}

/* ---------- 바깥에서 부르는 함수 ---------- */

static void draw_background(void)
{
	DrawRectangleGradientV(0, 0, VIEW_W, VIEW_H, BG_TOP, BG_BOTTOM);
}

void render_frame(const struct game *g, const struct interp *ip, double now, int connected)
{
	draw_background();
	if (g->state == ST_COUNTDOWN || g->state == ST_PLAYING)
		draw_match(g, ip, now);
	else
		draw_menu(g, now);

	if (!connected) {
		DrawRectangle(0, 0, VIEW_W, VIEW_H, Fade(BLACK, 0.6f));
		text_center("GAME NOT RUNNING", VIEW_W / 2, VIEW_H / 2 - 40, 80, RED);
	}
}

void render_waiting(double now)
{
	int dots = ((int)(now * 2.0)) % 4;
	char buf[32];

	draw_background();
	snprintf(buf, sizeof(buf), "WAITING FOR GAME%.*s", dots, "...");
	text_center(buf, VIEW_W / 2, VIEW_H / 2 - 40, 80, TEXT_DIM);
}
