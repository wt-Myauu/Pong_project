/*
 * pong.c — 퐁 게임 (1P: 사람 vs CPU, 2P: 사람 vs 사람)
 *
 * 흐름: 플레이어 선택 → (1P) 난이도 선택 → 카운트다운 → 경기
 *       1P 승리: 걸린 시간 표시 + 이니셜 입력 → 난이도별 랭킹(시간이 짧을수록 위)
 *       1P 패배, 2P 종료: 결과 표시 후 플레이어 선택으로
 *
 * 스레드 3개: 로직(main), 입력(로터리 2개), 화면(매트릭스, LCD, LED, 부저)
 *
 * 빌드: gcc -O2 -Wall -I../include -o pong_cpu pong.c -pthread
 */
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include "pong_dev.h"

#define FRAME_MS        16      /* 로직 한 프레임 */
#define BALL_TICKS      6       /* 공은 6프레임마다 한 칸 */
#define COUNTDOWN_FRAMES 180    /* 약 3초 */
#define MSG_FRAMES      180     /* 결과 화면을 보여 주는 시간 약 3초 */
#define PADDLE_LEN      3
#define LIVES_MAX       5
#define LEFT_X          0
#define RIGHT_X         (MATRIX_COLS - 1)

#define RANK_FILE       "ranking.txt"
#define RANK_MAX        10
#define NUM_LEVELS      3

enum { ST_MODE, ST_LEVEL, ST_COUNTDOWN, ST_PLAYING, ST_NAME, ST_RANK, ST_RESULT };
enum { MODE_1P, MODE_2P };

/* CPU 난이도 값 */
struct cpu_level {
	int react_x;     /* 공이 이 x 를 넘어오면 움직이기 시작 */
	int move_ticks;  /* 패들이 몇 프레임마다 한 칸 움직이는지 */
	int miss_pct;    /* 목표를 일부러 빗나가게 할 확률(%) */
};

/* 지금은 세 난이도 모두 1단계 값, 난이도별 값은 정해지면 수정 */
static const struct cpu_level CPU_LEVELS[NUM_LEVELS] = {
	{ 10, 8, 25 },   /* EASY */
	{ 10, 8, 25 },   /* NORMAL */
	{ 10, 8, 25 },   /* HARD */
};
static const char *LEVEL_NAMES[NUM_LEVELS] = { "EASY", "NORMAL", "HARD" };

struct game {
	int state;
	int mode;
	int level;
	int menu;        /* 플레이어 선택창에서 고른 칸 (0 = 1P, 1 = 2P) */
	int ball_x, ball_y, dx, dy;
	int paddle[2];   /* [0] 왼쪽(1P), [1] 오른쪽(CPU 또는 2P), 패들 맨 위 y */
	int lives[2];
	int winner;      /* 0 왼쪽, 1 오른쪽 */
	int frames;      /* 경기 시간 (첫 서브부터 센 프레임 수) */
	int countdown;
	int msg;         /* 결과 화면 남은 프레임 */
	int beep;        /* 부저를 켤 남은 프레임 */
	int tick;
	int pause;       /* 실점 뒤 잠깐 멈추는 남은 프레임 */
	int serve_dx;    /* 멈춤이 끝나면 서브할 방향 */
	int cpu_err;     /* 이번 공에서 CPU 가 빗나갈 칸 수 */
	int cpu_tick;
	char name[4];    /* 이니셜 3글자 */
	int name_pos;
	int rank;        /* 이번 기록의 순위, 0 = 순위권 밖 */
};

struct rank_entry {
	char name[4];
	int frames;
};

static struct game g;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile sig_atomic_t running = 1;
static int in_delta[2], in_press[2];   /* 입력 스레드가 쌓고 로직이 가져가며 비움 */
static struct rank_entry ranks[NUM_LEVELS][RANK_MAX];
static int rank_cnt[NUM_LEVELS];
static int need_save;
static int fd_rot[2], fd_matrix, fd_led, fd_lcd, fd_buzzer;

static void on_sigint(int sig)
{
	(void)sig;
	running = 0;
}

static int wrap(int v, int n)
{
	return ((v % n) + n) % n;
}

/* ---------- 랭킹 (파일 한 줄: EASY ABC 2625) ---------- */

static int rank_insert(int level, const char *name, int frames)
{
	struct rank_entry *r = ranks[level];
	int n = rank_cnt[level];
	int i = n;

	/* 시간이 같으면 먼저 세운 기록이 위 */
	while (i > 0 && r[i - 1].frames > frames)
		i--;
	if (i >= RANK_MAX)
		return 0;
	if (n == RANK_MAX)
		n--;
	memmove(&r[i + 1], &r[i], (n - i) * sizeof(r[0]));
	strncpy(r[i].name, name, 3);
	r[i].name[3] = '\0';
	r[i].frames = frames;
	rank_cnt[level] = n + 1;
	return i + 1;
}

static void rank_load(void)
{
	FILE *fp = fopen(RANK_FILE, "r");
	char lv[8], name[4];
	int frames, i;

	if (!fp)
		return;   /* 파일이 없으면 빈 랭킹 */
	while (fscanf(fp, "%7s %3s %d", lv, name, &frames) == 3)
		for (i = 0; i < NUM_LEVELS; i++)
			if (strcmp(lv, LEVEL_NAMES[i]) == 0)
				rank_insert(i, name, frames);
	fclose(fp);
}

static void rank_save(void)
{
	FILE *fp = fopen(RANK_FILE, "w");
	int i, j;

	if (!fp)
		return;
	for (i = 0; i < NUM_LEVELS; i++)
		for (j = 0; j < rank_cnt[i]; j++)
			fprintf(fp, "%s %s %d\n", LEVEL_NAMES[i], ranks[i][j].name, ranks[i][j].frames);
	fclose(fp);
}

/* 프레임 수를 "MM:SS.s" 로 */
static void format_time(int frames, char *buf, size_t len)
{
	int t = frames * FRAME_MS / 100;   /* 0.1초 단위 */

	snprintf(buf, len, "%02d:%02d.%d", t / 600, t / 10 % 60, t % 10);
}

/* ---------- 게임 규칙 ---------- */

static void move_paddle(int p, int delta)
{
	int y = g.paddle[p] + delta;

	if (y < 0)
		y = 0;
	if (y > MATRIX_ROWS - PADDLE_LEN)
		y = MATRIX_ROWS - PADDLE_LEN;
	g.paddle[p] = y;
}

/* 위아래 벽에 닿으면 입사각 = 반사각으로 튕김 */
static void step_y(int *y, int *dy)
{
	int ny = *y + *dy;

	if (ny < 0 || ny > MATRIX_ROWS - 1) {
		*dy = -*dy;
		ny = *y + *dy;
	}
	*y = ny;
}

/* 공이 CPU 패들 칸에 들어올 때의 y 를 미리 계산 */
static int predict_y(void)
{
	int x = g.ball_x, y = g.ball_y, dy = g.dy;

	while (x < RIGHT_X) {
		x++;
		step_y(&y, &dy);
	}
	return y;
}

/* CPU 쪽으로 새 공이 갈 때마다 이번에 빗나갈지 정함 */
static void cpu_new_ball(void)
{
	if (g.mode == MODE_1P && rand() % 100 < CPU_LEVELS[g.level].miss_pct)
		g.cpu_err = (rand() % 2) ? 2 : -2;
	else
		g.cpu_err = 0;
}

static void cpu_update(void)
{
	const struct cpu_level *lv = &CPU_LEVELS[g.level];
	int center = g.paddle[1] + PADDLE_LEN / 2;
	int target;

	if (g.dx > 0 && g.ball_x >= lv->react_x)
		target = predict_y() + g.cpu_err;
	else
		target = MATRIX_ROWS / 2;   /* 공이 멀면 가운데로 돌아감 */

	if (++g.cpu_tick < lv->move_ticks)
		return;
	g.cpu_tick = 0;

	if (target < center)
		move_paddle(1, -1);
	else if (target > center)
		move_paddle(1, 1);
}

static void serve(int dx)
{
	g.ball_x = MATRIX_COLS / 2;
	g.ball_y = rand() % (MATRIX_ROWS - 4) + 2;
	g.dx = dx;
	g.dy = (rand() % 2) ? 1 : -1;
	if (dx > 0)
		cpu_new_ball();
}

/* 패들의 맞은 칸(0 위, 1 가운데, 2 아래)에 따라 나가는 방향을 랜덤으로 고름 */
static void bounce(int cell)
{
	if (cell == 1)
		g.dy = rand() % 3 - 1;          /* 위 45°, 직진, 아래 45° */
	else
		g.dy = (rand() % 2) ? 1 : -1;   /* 위 45°, 아래 45° */
}

static void match_end(void)
{
	if (g.mode == MODE_1P && g.winner == 0) {
		g.state = ST_NAME;
		strcpy(g.name, "AAA");
		g.name_pos = 0;
	} else {
		g.state = ST_RESULT;
		g.msg = MSG_FRAMES;
	}
}

/* 공이 패들 칸에 들어갈 줄이나 지금 줄이 패들에 닿으면 맞은 것 */
static void paddle_check(int p)
{
	int ny = g.ball_y, ndy = g.dy;
	int cell;

	step_y(&ny, &ndy);
	cell = ny - g.paddle[p];
	if (cell < 0 || cell >= PADDLE_LEN)
		cell = g.ball_y - g.paddle[p];   /* 패들 모서리에 스친 공도 맞은 걸로 */

	if (cell >= 0 && cell < PADDLE_LEN) {
		bounce(cell);
		g.dx = -g.dx;
		g.ball_x += g.dx;
		step_y(&g.ball_y, &g.dy);
		g.beep = 3;
		if (p == 0)
			cpu_new_ball();
		return;
	}

	/* 놓치면 공이 패들 줄까지 들어간 모습을 잠깐 보여 줌 */
	g.ball_x += g.dx;
	g.ball_y = ny;
	g.lives[p]--;
	g.beep = 15;
	if (g.lives[p] == 0) {
		g.winner = 1 - p;
		match_end();
	} else {
		g.pause = 30;
		g.serve_dx = (p == 0) ? -1 : 1;   /* 실점한 쪽으로 다시 서브 */
	}
}

static void ball_move(void)
{
	if (g.dx < 0 && g.ball_x == LEFT_X + 1) {
		paddle_check(0);
		return;
	}
	if (g.dx > 0 && g.ball_x == RIGHT_X - 1) {
		paddle_check(1);
		return;
	}
	g.ball_x += g.dx;
	step_y(&g.ball_y, &g.dy);
}

static void match_start(int mode)
{
	g.mode = mode;
	g.paddle[0] = g.paddle[1] = (MATRIX_ROWS - PADDLE_LEN) / 2;
	g.lives[0] = g.lives[1] = LIVES_MAX;
	g.ball_x = MATRIX_COLS / 2;
	g.ball_y = MATRIX_ROWS / 2;
	g.pause = 0;
	g.frames = 0;
	g.state = ST_COUNTDOWN;
	g.countdown = COUNTDOWN_FRAMES;
}

static void logic_tick(const int *delta, const int *press)
{
	if (g.beep > 0)
		g.beep--;

	switch (g.state) {
	case ST_MODE:
		g.menu = wrap(g.menu + delta[0], 2);
		if (press[0]) {
			if (g.menu == 0)
				g.state = ST_LEVEL;
			else
				match_start(MODE_2P);
		}
		break;
	case ST_LEVEL:
		g.level = wrap(g.level + delta[0], NUM_LEVELS);
		if (press[0])
			match_start(MODE_1P);
		break;
	case ST_COUNTDOWN:
		move_paddle(0, delta[0]);
		if (g.mode == MODE_2P)
			move_paddle(1, delta[1]);
		if (g.countdown % 60 == 0)
			g.beep = 5;
		if (--g.countdown == 0) {
			g.state = ST_PLAYING;
			serve(-1);
		}
		break;
	case ST_PLAYING:
		g.frames++;   /* 카운트다운이 끝난 순간부터 시간을 셈 */
		move_paddle(0, delta[0]);
		if (g.mode == MODE_2P)
			move_paddle(1, delta[1]);
		if (g.pause > 0) {
			if (--g.pause == 0)
				serve(g.serve_dx);
			break;
		}
		if (g.mode == MODE_1P)
			cpu_update();
		if (++g.tick % BALL_TICKS == 0)
			ball_move();
		break;
	case ST_NAME:
		g.name[g.name_pos] = 'A' + wrap(g.name[g.name_pos] - 'A' + delta[0], 26);
		if (press[0] && ++g.name_pos == 3) {
			g.rank = rank_insert(g.level, g.name, g.frames);
			need_save = 1;
			g.state = ST_RANK;
			g.msg = MSG_FRAMES;
		}
		break;
	case ST_RANK:
	case ST_RESULT:
		if (--g.msg == 0 || press[0]) {
			g.state = ST_MODE;
			g.menu = 0;
		}
		break;
	}
}

/* ---------- 입력 스레드 ---------- */

static void *input_thread(void *arg)
{
	struct rotary_data rd;
	int i;

	(void)arg;
	while (running) {
		int delta[2] = { 0, 0 }, press[2] = { 0, 0 };

		for (i = 0; i < 2; i++) {
			if (read(fd_rot[i], &rd, sizeof(rd)) == sizeof(rd)) {
				delta[i] = rd.delta;
				press[i] = rd.pressed;
			}
		}

		if (delta[0] || delta[1] || press[0] || press[1]) {
			pthread_mutex_lock(&g_lock);
			for (i = 0; i < 2; i++) {
				in_delta[i] += delta[i];
				in_press[i] += press[i];
			}
			pthread_mutex_unlock(&g_lock);
		}
		usleep(1000);
	}
	return NULL;
}

/* ---------- 화면 스레드 ---------- */

static void set_dot(unsigned char *bmp, int x, int y)
{
	bmp[y * MATRIX_ROW_BYTES + x / 8] |= 0x80 >> (x % 8);
}

static void build_bitmap(const struct game *s, unsigned char *bmp)
{
	int i;

	memset(bmp, 0, MATRIX_BYTES);
	if (s->state != ST_COUNTDOWN && s->state != ST_PLAYING)
		return;
	for (i = 0; i < PADDLE_LEN; i++) {
		set_dot(bmp, LEFT_X, s->paddle[0] + i);
		set_dot(bmp, RIGHT_X, s->paddle[1] + i);
	}
	set_dot(bmp, s->ball_x, s->ball_y);
}

static void build_lcd(const struct game *s, char *buf)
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
	case ST_COUNTDOWN:
		snprintf(l1, sizeof(l1), "READY   %d", (s->countdown - 1) / 60 + 1);
		if (s->mode == MODE_1P)
			snprintf(l2, sizeof(l2), "VS CPU %s", LEVEL_NAMES[s->level]);
		else
			snprintf(l2, sizeof(l2), "1P VS 2P");
		break;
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
	snprintf(buf, 33, "%-16.16s%-16.16s", l1, l2);
}

/* 경기 중에만 켬: 왼쪽 LED 5개 = 1P 목숨, 오른쪽 5개 = CPU 또는 2P 목숨 */
static unsigned short build_led(const struct game *s)
{
	unsigned short v = 0;
	int i;

	if (s->state != ST_COUNTDOWN && s->state != ST_PLAYING)
		return 0;
	for (i = 0; i < s->lives[0]; i++)
		v |= 1 << i;
	for (i = 0; i < s->lives[1]; i++)
		v |= 1 << (5 + i);
	return v;
}

/* 화면 갱신은 한 번 실패해도 다음 프레임에 다시 쓰므로 결과는 무시 */
static void dev_write(int fd, const void *buf, size_t len)
{
	ssize_t r = write(fd, buf, len);

	(void)r;
}

static void *display_thread(void *arg)
{
	struct game snap;
	unsigned char bmp[MATRIX_BYTES];
	char lcd[33], old_lcd[33] = "";
	unsigned short led, old_led = 0xffff;
	int old_beep = 0;

	(void)arg;
	ioctl(fd_lcd, LCD_CLEAR);

	while (running) {
		pthread_mutex_lock(&g_lock);
		snap = g;
		pthread_mutex_unlock(&g_lock);

		build_bitmap(&snap, bmp);
		build_lcd(&snap, lcd);
		led = build_led(&snap);

		dev_write(fd_matrix, bmp, MATRIX_BYTES);

		/* LCD 와 LED 는 느려서 바뀔 때만 씀 */
		if (strcmp(lcd, old_lcd) != 0) {
			dev_write(fd_lcd, lcd, 32);
			strcpy(old_lcd, lcd);
		}
		if (led != old_led) {
			dev_write(fd_led, &led, 2);
			old_led = led;
		}
		if ((snap.beep > 0) != old_beep) {
			old_beep = snap.beep > 0;
			ioctl(fd_buzzer, old_beep ? BUZZER_ON : BUZZER_OFF);
		}

		usleep(FRAME_MS * 1000);
	}

	/* 끝날 때 장치를 모두 끔 */
	led = 0;
	ioctl(fd_matrix, MATRIX_CLEAR);
	dev_write(fd_led, &led, 2);
	ioctl(fd_lcd, LCD_CLEAR);
	ioctl(fd_buzzer, BUZZER_OFF);
	return NULL;
}

/* 장치 파일을 모두 열고, 하나라도 실패하면 어떤 장치인지 알려 줌 */
static int open_devices(void)
{
	struct { int *fd; const char *path; int flags; } devs[] = {
		{ &fd_rot[0], DEV_ROTARY0, O_RDONLY },
		{ &fd_rot[1], DEV_ROTARY1, O_RDONLY },
		{ &fd_matrix, DEV_MATRIX,  O_WRONLY },
		{ &fd_led,    DEV_LED,     O_WRONLY },
		{ &fd_lcd,    DEV_LCD,     O_WRONLY },
		{ &fd_buzzer, DEV_BUZZER,  O_WRONLY },
	};
	int n = sizeof(devs) / sizeof(devs[0]);
	int i;

	for (i = 0; i < n; i++)
		*devs[i].fd = -1;
	for (i = 0; i < n; i++) {
		*devs[i].fd = open(devs[i].path, devs[i].flags);
		if (*devs[i].fd < 0) {
			perror(devs[i].path);
			return -1;
		}
	}
	return 0;
}

static void close_devices(void)
{
	int fds[] = { fd_rot[0], fd_rot[1], fd_matrix, fd_led, fd_lcd, fd_buzzer };
	int i;

	for (i = 0; i < 6; i++)
		if (fds[i] >= 0)
			close(fds[i]);
}

/* ---------- 로직 (main) ---------- */

int main(void)
{
	pthread_t th_input, th_display;

	if (open_devices() < 0) {
		fprintf(stderr, "드라이버 모듈(insmod)이 올라가 있는지 확인하세요\n");
		close_devices();
		return 1;
	}

	signal(SIGINT, on_sigint);
	srand(time(NULL));
	rank_load();
	g.state = ST_MODE;

	pthread_create(&th_input, NULL, input_thread, NULL);
	pthread_create(&th_display, NULL, display_thread, NULL);

	while (running) {
		int save;

		pthread_mutex_lock(&g_lock);
		logic_tick(in_delta, in_press);
		memset(in_delta, 0, sizeof(in_delta));
		memset(in_press, 0, sizeof(in_press));
		save = need_save;
		need_save = 0;
		pthread_mutex_unlock(&g_lock);

		if (save)
			rank_save();   /* 파일 쓰기는 잠금 밖에서 */
		usleep(FRAME_MS * 1000);
	}

	pthread_join(th_input, NULL);
	pthread_join(th_display, NULL);
	close_devices();
	return 0;
}
