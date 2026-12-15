/*
 * view.c — 매트릭스 비트맵, LCD 글자, LED 비트 만들기
 */
#include <stdio.h>
#include <string.h>
#include "game.h"
#include "rank.h"

/* 프레임 수를 "MM:SS.s" 로 */
static void format_time(int frames, char *buf, size_t len)
{
	int tenths = frames * FRAME_MS / 100;   /* 프레임 → 0.1초 단위 (1프레임 = FRAME_MS ms, 0.1초 = 100 ms) */
	int min = tenths / 600;                 /* 1분 = 600 × 0.1초 */
	int sec = tenths / 10 % 60;             /* 전체 초에서 분을 뺀 나머지 초 */
	int tenth = tenths % 10;                /* 소수점 아래 한 자리 */

	snprintf(buf, len, "%02d:%02d.%d", min, sec, tenth);
}

/* (x, y) 칸을 켬. 한 행은 MATRIX_ROW_BYTES(3) 바이트, 한 바이트에 8칸이 왼쪽부터 높은 비트로 들어감 */
static void set_dot(unsigned char *bmp, int x, int y)
{
	int byte_idx = y * MATRIX_ROW_BYTES + x / 8;   /* 몇 번째 바이트인지 */
	unsigned char bit = 0x80 >> (x % 8);           /* 그 바이트 안의 비트 (x % 8 = 0 이면 맨 왼쪽 0x80) */

	bmp[byte_idx] |= bit;
}

void build_bitmap(const struct game *s, unsigned char *bmp)
{
	int i;

	memset(bmp, 0, MATRIX_BYTES);
	if (s->state != ST_COUNTDOWN && s->state != ST_PLAYING)
		return;
	for (i = 0; i < PADDLE_LEN; i++) {
		set_dot(bmp, s->paddle[0] + i, BOTTOM_Y);
		set_dot(bmp, s->paddle[1] + i, TOP_Y);
	}
	set_dot(bmp, s->ball_x, s->ball_y);
}

void build_lcd(const struct game *s, char *buf)
{
	char l1[32], l2[32], t[16];

	format_time(s->frames, t, sizeof(t));

	switch (s->state) {
	case ST_MODE:
		snprintf(l1, sizeof(l1), "SELECT PLAYER");
		snprintf(l2, sizeof(l2), "%c1P      %c2P",
			 s->menu == 0 ? '>' : ' ', s->menu == 1 ? '>' : ' ');
		break;
	case ST_LEVEL:
		snprintf(l1, sizeof(l1), "SELECT LEVEL");
		snprintf(l2, sizeof(l2), "< %s >", LEVEL_NAMES[s->level]);
		break;
	case ST_COUNTDOWN: {
		/* 남은 초를 올림해서 표시: countdown 180~121 → 3, 120~61 → 2, 60~1 → 1 */
		int sec_left = (s->countdown - 1) / 60 + 1;

		snprintf(l1, sizeof(l1), "READY   %d", sec_left);
		if (s->mode == MODE_1P)
			snprintf(l2, sizeof(l2), "VS CPU %s", LEVEL_NAMES[s->level]);
		else
			snprintf(l2, sizeof(l2), "1P VS 2P");
		break;
	}
	case ST_PLAYING:
		if (s->mode == MODE_1P)
			snprintf(l1, sizeof(l1), "YOU %d   CPU %d", s->lives[0], s->lives[1]);
		else
			snprintf(l1, sizeof(l1), "1P %d    2P %d", s->lives[0], s->lives[1]);
		snprintf(l2, sizeof(l2), "TIME %s", t);
		break;
	case ST_NAME:
		snprintf(l1, sizeof(l1), "CLEAR %s", t);
		snprintf(l2, sizeof(l2), "NAME: %.*s%c", s->name_pos + 1, s->name,
			 s->name_pos < 2 ? '_' : ' ');
		break;
	case ST_RANK:
		snprintf(l1, sizeof(l1), "%s %s", LEVEL_NAMES[s->level], t);
		if (s->rank)
			snprintf(l2, sizeof(l2), "%s  RANK %d", s->name, s->rank);
		else
			snprintf(l2, sizeof(l2), "%s  NO RANK", s->name);
		break;
	default:
		if (s->mode == MODE_1P)
			snprintf(l1, sizeof(l1), "CPU WIN");
		else
			snprintf(l1, sizeof(l1), "%s WIN!", s->winner == 0 ? "1P" : "2P");
		snprintf(l2, sizeof(l2), "TIME %s", t);
		break;
	}
	/* %-16.16s: 16글자보다 길면 자르고, 짧으면 오른쪽을 공백으로 채워 딱 16칸 */
	snprintf(buf, 33, "%-16.16s%-16.16s", l1, l2);
}

unsigned short build_led(const struct game *s)
{
	unsigned short v = 0;   /* 비트 i 가 1 이면 i 번 LED 켜짐 */
	int cpu_first_led = 5;  /* 오른쪽 목숨 LED 는 5번부터 */
	int i;

	if (s->state != ST_COUNTDOWN && s->state != ST_PLAYING)
		return 0;
	for (i = 0; i < s->lives[0]; i++)
		v |= 1 << i;                        /* LED 0 ~ 4: 1P 목숨 */
	for (i = 0; i < s->lives[1]; i++)
		v |= 1 << (cpu_first_led + i);      /* LED 5 ~ 9: CPU 또는 2P 목숨 */
	return v;
}
