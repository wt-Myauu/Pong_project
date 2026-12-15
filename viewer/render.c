/*
 * render.c — 경기장, 패들, 공, 양옆 정보 패널, 메뉴 화면 그리기
 *
 * [이 파일이 하는 일]
 *   게임 상태(struct game)를 받아서 "지금 화면에 무엇을 어디에 그릴지"만 정한다.
 *   게임 규칙은 전혀 바꾸지 않는다. 그림 도구는 raylib 라이브러리의 Draw... 함수들이다.
 *
 * [화면 구성]
 *   ┌─────────┬──────────────────┬─────────┐
 *   │ 왼쪽 패널 │      경기장        │ 오른쪽 패널│
 *   │ (이름·목숨)│ (LED 판 + 패들 + 공) │ (이름·목숨)│
 *   └─────────┴──────────────────┴─────────┘
 *   경기 중이 아니면(메뉴, 결과, 순위) 가운데에 큰 글자로 메뉴 화면을 그린다.
 *
 * [읽는 순서 추천]
 *   맨 아래 render_frame() → draw_match() / draw_menu() → 그 안의 작은 그리기 함수들
 *
 * 화면 글자는 영어로 쓴다 (raylib 기본 글꼴에는 한글이 없음).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "raylib.h"
#include "rank.h"
#include "render.h"

/* ================= 색 ================= */
/* 색은 { 빨강, 초록, 파랑, 불투명도 } 이고, 각각 0~255 */
static const Color BG_TOP    = { 12, 16, 36, 255 };   /* 배경 위쪽 (짙은 남색) */
static const Color BG_BOTTOM = { 4, 6, 16, 255 };     /* 배경 아래쪽 (거의 검정) */
static const Color LED_OFF   = { 48, 14, 20, 255 };   /* 꺼진 LED 칸 (실제 788BS 매트릭스 느낌) */
static const Color FRAME_COL = { 70, 90, 140, 255 };  /* 경기장 테두리 */
static const Color P1_COL    = { 0, 210, 255, 255 };  /* 아래쪽 1P: 하늘색 */
static const Color CPU_COL   = { 255, 130, 40, 255 }; /* 위쪽 CPU: 주황색 */
static const Color P2_COL    = { 255, 70, 200, 255 }; /* 위쪽 2P: 분홍색 */
static const Color BALL_COL  = { 255, 244, 190, 255 };/* 공: 연한 노랑 */
static const Color TEXT_DIM  = { 140, 150, 180, 255 };/* 흐린 안내 글자 */

/* ================= 화면 방향과 경기장 크기 =================
 *
 * 게임 속 판(가로 24 x 세로 16)을 모니터에 어떻게 돌려서 놓을지 기억하는 값들.
 * render_set_orient() 가 방향 코드를 보고 정한다. 기본값은 "TR-v" 와 같다.
 */
static int sideways = 1;           /* 1 이면 판을 90도 돌려 세움 (게임의 가로 24칸이 화면의 세로가 됨) */
static int mirror_left_right = 1;  /* 1 이면 화면 좌우를 뒤집음 */
static int mirror_up_down = 0;     /* 1 이면 화면 위아래를 뒤집음 */
static int field_cols = MATRIX_ROWS; /* 화면에 보이는 경기장의 가로 칸 수 */
static int field_rows = MATRIX_COLS; /* 화면에 보이는 경기장의 세로 칸 수 */
static float cell_px = 40.0f;      /* 한 칸이 화면에서 몇 픽셀인지 */
static float field_left, field_top;/* 경기장 왼쪽 위 모서리의 화면 위치(픽셀) */

/* 방향이 정해지면 경기장 크기와 위치를 다시 계산 */
static void compute_field_layout(void)
{
	field_cols = sideways ? MATRIX_ROWS : MATRIX_COLS;
	field_rows = sideways ? MATRIX_COLS : MATRIX_ROWS;
	cell_px = 960.0f / field_rows;                       /* 경기장 높이 960px (위아래 여백 60px 씩) */
	field_left = (VIEW_W - field_cols * cell_px) / 2.0f;  /* 가로 가운데 정렬 */
	field_top = (VIEW_H - field_rows * cell_px) / 2.0f;   /* 세로 가운데 정렬 */
}

int render_set_orient(const char *code)
{
	const char *corners[4] = { "TL", "TR", "BL", "BR" };
	int corner;   /* 0 왼쪽 위, 1 오른쪽 위, 2 왼쪽 아래, 3 오른쪽 아래 */

	/* 모양 검사: 4글자이고 "XX-h" 또는 "XX-v" 꼴이어야 함 */
	if (!code || strlen(code) != 4 || code[2] != '-' || (code[3] != 'h' && code[3] != 'v'))
		return 0;
	/* 앞 두 글자가 네 모서리 중 어느 것인지 찾음 */
	for (corner = 0; corner < 4; corner++)
		if (strncmp(code, corners[corner], 2) == 0)
			break;
	if (corner == 4)
		return 0;
	sideways = (code[3] == 'v');
	mirror_left_right = (corner == 1 || corner == 3);   /* (0,0) 이 오른쪽에 보임 */
	mirror_up_down = (corner == 2 || corner == 3);      /* (0,0) 이 아래쪽에 보임 */
	compute_field_layout();
	return 1;
}

/* 게임 속 칸 위치 → 화면에 보이는 칸 위치 (방향에 맞춰 돌리고 뒤집음)
 * 칸 위치는 소수점이 있어도 되고, 칸 한가운데가 정수다 */
static void game_cell_to_field_cell(float gx, float gy, float *col, float *row)
{
	float a = sideways ? gy : gx;
	float b = sideways ? gx : gy;

	*col = mirror_left_right ? (field_cols - 1) - a : a;
	*row = mirror_up_down ? (field_rows - 1) - b : b;
}

/* 게임 속 칸 위치 → 화면 픽셀 위치 (그 칸의 한가운데) */
static Vector2 cell_to_pixel(float gx, float gy)
{
	float col, row;
	Vector2 p;

	game_cell_to_field_cell(gx, gy, &col, &row);
	p.x = field_left + (col + 0.5f) * cell_px;
	p.y = field_top + (row + 0.5f) * cell_px;
	return p;
}

/* 게임 속 사각형(가로 x0~x1, 세로 y0~y1) → 화면 사각형
 * 판을 돌리거나 뒤집어도 화면에서는 항상 반듯한 사각형이 되도록 모서리를 다시 고름 */
static Rectangle cells_to_pixel_rect(float x0, float x1, float y0, float y1)
{
	Vector2 a = cell_to_pixel(x0, y0), b = cell_to_pixel(x1, y1);
	Rectangle r;

	r.x = fminf(a.x, b.x);
	r.y = fminf(a.y, b.y);
	r.width = fabsf(b.x - a.x);
	r.height = fabsf(b.y - a.y);
	return r;
}

/* 위쪽 플레이어 색: 1인 모드면 CPU(주황), 2인 모드면 2P(분홍) */
static Color top_player_color(const struct game *g)
{
	return (g->mode == MODE_1P) ? CPU_COL : P2_COL;
}

/* 글자를 가로 가운데(center_x)에 맞춰 쓰기 */
static void draw_text_centered(const char *s, int center_x, int y, int size, Color c)
{
	DrawText(s, center_x - MeasureText(s, size) / 2, y, size, c);
}

/* 게임 프레임 수 → "분:초.0.1초" 글자 (예: 01:23.4) */
static void format_time(int frames, char *buf, size_t len)
{
	int tenths = frames * FRAME_MS / 100;   /* 0.1초 단위로 센 시간 */

	snprintf(buf, len, "%02d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
}

/* ================= 경기장 ================= */

static void draw_field(void)
{
	/* 경기장보다 사방으로 12px 큰 둥근 상자 = 테두리 */
	Rectangle box = { field_left - 12, field_top - 12, field_cols * cell_px + 24, field_rows * cell_px + 24 };
	int x, y;
	float seg;

	DrawRectangleRounded(box, 0.03f, 8, (Color){ 8, 8, 14, 255 });
	DrawRectangleRoundedLinesEx(box, 0.03f, 8, 3.0f, FRAME_COL);

	/* 실제 매트릭스와 같은 자리에 "꺼진 LED" 동그라미를 깔아 둠 */
	for (y = 0; y < MATRIX_ROWS; y++)
		for (x = 0; x < MATRIX_COLS; x++)
			DrawCircleV(cell_to_pixel((float)x, (float)y), cell_px * 0.30f, LED_OFF);

	/* 가운데 점선: 위아래 진영의 경계(게임 속 세로 7.5 줄)를 따라 짧은 선을 띄엄띄엄 그림 */
	for (seg = -0.5f; seg + 0.5f <= MATRIX_COLS - 0.5f; seg += 2.0f / 3.0f) {
		Vector2 p = cell_to_pixel(seg + 1.0f / 6.0f, MATRIX_ROWS / 2 - 0.5f);
		Vector2 q = cell_to_pixel(seg + 0.5f, MATRIX_ROWS / 2 - 0.5f);

		DrawLineEx(p, q, 4.0f, (Color){ 90, 100, 140, 120 });
	}
}

/* 패들 하나 그리기. left = 패들의 맨 왼쪽 칸, row = 패들이 있는 줄 */
static void draw_paddle(float left, int row, Color c)
{
	/* 패들은 가로 3칸(PADDLE_LEN) 길이, 두께는 0.6칸 */
	Rectangle body = cells_to_pixel_rect(left - 0.4f, left + PADDLE_LEN - 0.6f, row - 0.3f, row + 0.3f);
	/* 패들 둘레에 은은하게 번지는 빛 (사방 8px 더 크게, 흐리게) */
	Rectangle glow = { body.x - 8, body.y - 8, body.width + 16, body.height + 16 };

	DrawRectangleRounded(glow, 0.8f, 8, Fade(c, 0.18f));
	DrawRectangleRounded(body, 0.8f, 8, c);
}

/* 공 그리기: 흐린 큰 원 2개(빛 번짐) 위에 진한 작은 원 1개 */
static void draw_ball(struct fpos pos)
{
	Vector2 center = cell_to_pixel(pos.x, pos.y);

	DrawCircleV(center, cell_px * 0.75f, Fade(BALL_COL, 0.08f));
	DrawCircleV(center, cell_px * 0.52f, Fade(BALL_COL, 0.18f));
	DrawCircleV(center, cell_px * 0.35f, BALL_COL);
}

/* ================= 양옆 정보 패널 ================= */

/* 목숨 동그라미 5개: 남은 목숨은 꽉 찬 원, 잃은 목숨은 테두리만 */
static void draw_lives(int center_x, int y, int lives, Color c)
{
	int i;

	for (i = 0; i < LIVES_MAX; i++) {
		Vector2 dot = { (float)(center_x - 80 + i * 40), (float)y };

		if (i < lives)
			DrawCircleV(dot, 14, c);
		else
			DrawCircleLinesV(dot, 14, Fade(c, 0.5f));
	}
}

/* 플레이어 한 명의 이름과 그 아래 목숨 */
static void draw_player(int center_x, int y, const char *label, int lives, Color c)
{
	draw_text_centered(label, center_x, y, 56, c);
	draw_lives(center_x, y + 100, lives, c);
}

/* 경기 정보: 모드, (1인 모드면) 난이도, 경과 시간 */
static void draw_info(const struct game *g, int center_x, int y)
{
	char time_text[16];

	draw_text_centered("MODE", center_x, y, 28, TEXT_DIM);
	draw_text_centered(g->mode == MODE_1P ? "1P VS CPU" : "1P VS 2P", center_x, y + 38, 32, RAYWHITE);
	if (g->mode == MODE_1P) {
		draw_text_centered("LEVEL", center_x, y + 110, 28, TEXT_DIM);
		draw_text_centered(LEVEL_NAMES[g->level], center_x, y + 148, 36, CPU_COL);
	}
	format_time(g->frames, time_text, sizeof(time_text));
	draw_text_centered("TIME", center_x, y + 230, 28, TEXT_DIM);
	draw_text_centered(time_text, center_x, y + 268, 40, RAYWHITE);
}

/* 양옆 패널 배치: 플레이어 정보가 자기 패들과 같은 쪽에 오도록 위치를 고름 */
static void draw_side_panels(const struct game *g)
{
	const char *top_name = (g->mode == MODE_1P) ? "CPU" : "2P";
	const char *me_name = (g->mode == MODE_1P) ? "YOU" : "1P";
	Vector2 my_paddle = cell_to_pixel(MATRIX_COLS / 2, BOTTOM_Y);   /* 1P 패들 줄이 화면 어디에 있는지 */
	int left_x = (int)(field_left / 2);                             /* 왼쪽 패널의 가운데 */
	int right_x = (int)(VIEW_W - field_left / 2);                   /* 오른쪽 패널의 가운데 */

	if (sideways) {
		/* 판을 세운 경우: 패들이 화면 왼쪽 끝·오른쪽 끝에 있으니 각자 자기 쪽 패널에 표시 */
		int me_x = (my_paddle.x < VIEW_W / 2) ? left_x : right_x;
		int top_x = (me_x == left_x) ? right_x : left_x;

		draw_player(me_x, 120, me_name, g->lives[0], P1_COL);
		draw_player(top_x, 120, top_name, g->lives[1], top_player_color(g));
		draw_info(g, left_x, 560);
	} else {
		/* 판을 눕힌 경우: 왼쪽 패널 위아래에 두 플레이어, 오른쪽 패널에 경기 정보 */
		int me_y = (my_paddle.y > VIEW_H / 2) ? VIEW_H - 260 : 80;
		int top_y = (me_y == 80) ? VIEW_H - 260 : 80;

		draw_player(left_x, me_y, me_name, g->lives[0], P1_COL);
		draw_player(left_x, top_y, top_name, g->lives[1], top_player_color(g));
		draw_info(g, right_x, 80);
	}
}

/* ================= 경기 화면 ================= */

static void draw_match(const struct game *g, const struct interp *ip, double now)
{
	draw_field();
	draw_paddle(ip->paddle_left[1], TOP_Y, top_player_color(g));
	draw_paddle(ip->paddle_left[0], BOTTOM_Y, P1_COL);
	draw_ball(interp_ball(ip, now));   /* 공은 부드럽게 보간한 위치에 그림 */
	draw_side_panels(g);

	/* 경기 시작 전 3, 2, 1 카운트다운: 숫자가 커졌다가 작아지며 흐려짐 */
	if (g->state == ST_COUNTDOWN) {
		char number[12];
		float phase = (g->countdown % 60) / 60.0f;   /* 1초 안에서 1 → 0 으로 줄어듦 */
		int size = 160 + (int)(phase * 80);

		snprintf(number, sizeof(number), "%d", (g->countdown - 1) / 60 + 1);
		draw_text_centered(number, VIEW_W / 2, VIEW_H / 2 - size / 2, size,
				   Fade(RAYWHITE, 0.4f + 0.6f * phase));
	}
}

/* ================= 메뉴·결과 화면 ================= */

/* 메뉴 선택지 하나. selected = 1 이면 테두리 상자로 강조 */
static void draw_choice(const char *label, int center_x, int y, int selected, Color c)
{
	int w = MeasureText(label, 64) + 80;
	Rectangle box = { (float)(center_x - w / 2), (float)(y - 20), (float)w, 104 };

	if (selected) {
		DrawRectangleRounded(box, 0.3f, 8, Fade(c, 0.2f));
		DrawRectangleRoundedLinesEx(box, 0.3f, 8, 4.0f, c);
	}
	draw_text_centered(label, center_x, y, 64, selected ? c : TEXT_DIM);
}

/* 게임 단계(state)에 따라 알맞은 메뉴 화면을 그림 */
static void draw_menu(const struct game *g, double now)
{
	char time_text[16], buf[64];
	int i, blink = ((int)(now * 2.0)) % 2;   /* 0.5초마다 0, 1 을 오가며 깜빡임 */

	format_time(g->frames, time_text, sizeof(time_text));

	switch (g->state) {
	case ST_MODE:     /* 모드 고르기: 1P VS CPU / 1P VS 2P */
		draw_text_centered("PONG ARENA", VIEW_W / 2, 220, 120, RAYWHITE);
		draw_choice("1P  VS CPU", VIEW_W / 2 - 320, 560, g->menu == 0, CPU_COL);
		draw_choice("1P  VS 2P", VIEW_W / 2 + 320, 560, g->menu == 1, P2_COL);
		draw_text_centered("TURN THE KNOB, PRESS TO SELECT", VIEW_W / 2, 860, 32, TEXT_DIM);
		break;
	case ST_LEVEL:    /* 난이도 고르기: EASY / NORMAL / HARD */
		draw_text_centered("SELECT LEVEL", VIEW_W / 2, 220, 96, RAYWHITE);
		for (i = 0; i < NUM_LEVELS; i++)
			draw_choice(LEVEL_NAMES[i], VIEW_W / 2 + (i - 1) * 480, 560, g->level == i, CPU_COL);
		break;
	case ST_NAME:     /* 1인 모드에서 이겼을 때: 기록과 이름 3글자 입력 */
		draw_text_centered("YOU WIN!", VIEW_W / 2, 180, 120, P1_COL);
		snprintf(buf, sizeof(buf), "CLEAR TIME  %s", time_text);
		draw_text_centered(buf, VIEW_W / 2, 360, 56, RAYWHITE);
		draw_text_centered("ENTER YOUR NAME", VIEW_W / 2, 520, 40, TEXT_DIM);
		for (i = 0; i < 3; i++) {
			char letter[2] = { g->name[i], '\0' };
			int x = VIEW_W / 2 + (i - 1) * 140;

			if (i > g->name_pos)
				letter[0] = '_';   /* 아직 안 고른 자리는 밑줄 */
			draw_text_centered(letter, x, 600, 120, i == g->name_pos ? P1_COL : RAYWHITE);
			if (i == g->name_pos && blink)
				DrawRectangle(x - 45, 740, 90, 8, P1_COL);   /* 지금 고르는 자리 아래 깜빡이는 막대 */
		}
		break;
	case ST_RANK:     /* 이름 입력 후: 이번 기록과 순위 */
		draw_text_centered(LEVEL_NAMES[g->level], VIEW_W / 2, 200, 64, CPU_COL);
		snprintf(buf, sizeof(buf), "%s   %s", g->name, time_text);
		draw_text_centered(buf, VIEW_W / 2, 360, 72, RAYWHITE);
		if (g->rank)
			snprintf(buf, sizeof(buf), "RANK  %d", g->rank);
		else
			snprintf(buf, sizeof(buf), "NO RANK");
		draw_text_centered(buf, VIEW_W / 2, 520, 140, g->rank == 1 ? GOLD : P1_COL);
		break;
	default:          /* ST_RESULT: 경기 결과 (누가 이겼나) */
		if (g->mode == MODE_1P)
			draw_text_centered("CPU WINS", VIEW_W / 2, 360, 140, CPU_COL);
		else
			draw_text_centered(g->winner == 0 ? "1P WINS!" : "2P WINS!", VIEW_W / 2, 360, 140,
					   g->winner == 0 ? P1_COL : P2_COL);
		snprintf(buf, sizeof(buf), "TIME  %s", time_text);
		draw_text_centered(buf, VIEW_W / 2, 580, 56, RAYWHITE);
		break;
	}
}

/* ================= 바깥(pong_view.c)에서 부르는 함수 ================= */

/* 위는 남색, 아래는 검정으로 자연스럽게 이어지는 배경 */
static void draw_background(void)
{
	DrawRectangleGradientV(0, 0, VIEW_W, VIEW_H, BG_TOP, BG_BOTTOM);
}

void render_frame(const struct game *g, const struct interp *ip, double now, int connected)
{
	draw_background();
	if (g->state == ST_COUNTDOWN || g->state == ST_PLAYING)
		draw_match(g, ip, now);   /* 경기 중: 경기장 화면 */
	else
		draw_menu(g, now);        /* 경기 전후: 메뉴·결과 화면 */

	/* 게임이 1초 넘게 새 상태를 안 보내면, 화면을 어둡게 덮고 안내 */
	if (!connected) {
		DrawRectangle(0, 0, VIEW_W, VIEW_H, Fade(BLACK, 0.6f));
		draw_text_centered("GAME NOT RUNNING", VIEW_W / 2, VIEW_H / 2 - 40, 80, RED);
	}
}

void render_waiting(double now)
{
	int dots = ((int)(now * 2.0)) % 4;   /* 0.5초마다 점이 하나씩 늘어남: "", ".", "..", "..." */
	char buf[32];

	draw_background();
	snprintf(buf, sizeof(buf), "WAITING FOR GAME%.*s", dots, "...");
	draw_text_centered(buf, VIEW_W / 2, VIEW_H / 2 - 40, 80, TEXT_DIM);
}
