/*
 * game.h — 게임 상수, 게임 상태, 규칙(game.c)과 화면 내용(view.c) 함수
 *
 * game.c, view.c 는 장치 I/O 도 스레드도 쓰지 않는다.
 * 그래서 파이 없이 PC 에서도 컴파일·테스트할 수 있다.
 */
#ifndef GAME_H
#define GAME_H

#include "pong_dev.h"   /* MATRIX_COLS, MATRIX_ROWS */

/* ---------- 상수: 속도, 시간, 크기를 조정할 때는 여기만 고친다 ---------- */
#define FRAME_MS         16      /* 로직 한 프레임 */
#define BALL_TICKS       6       /* 공은 6프레임마다 한 칸 */
#define COUNTDOWN_FRAMES 180     /* 약 3초 */
#define MSG_FRAMES       180     /* 결과 화면을 보여 주는 시간 약 3초 */
#define PADDLE_LEN       3
#define LIVES_MAX        5
#define TOP_Y            0                   /* CPU 또는 2P 패들 줄 */
#define BOTTOM_Y         (MATRIX_ROWS - 1)   /* 1P 패들 줄 */
#define NUM_LEVELS       3       /* EASY, NORMAL, HARD */

/* ---------- CPU 난이도 (값은 game.c 의 CPU_LEVELS 표) ---------- */
struct cpu_level {
	int react_y;     /* 위로 오는 공이 이 y 까지 올라오면 움직이기 시작 */
	int move_ticks;  /* 패들이 몇 프레임마다 한 칸 움직이는지 */
	int miss_pct;    /* 목표를 일부러 빗나가게 할 확률(%) */
	int think;       /* 판단 방식: 1 단순 계산, 2 노려 치기, 3 시뮬레이션 */
	int sims;        /* 3단계: 후보 하나당 시뮬레이션 횟수 */
};

extern const struct cpu_level CPU_LEVELS[NUM_LEVELS];

/* ---------- 게임 상태 ---------- */
struct rank_table;

enum { ST_MODE, ST_LEVEL, ST_COUNTDOWN, ST_PLAYING, ST_NAME, ST_RANK, ST_RESULT };
enum { MODE_1P, MODE_2P };

struct game {
	int state;
	int mode;
	int level;
	int menu;        /* 플레이어 선택창에서 고른 칸 (0 = 1P, 1 = 2P) */
	int ball_x, ball_y;
	int dx;          /* 공의 좌우 기울기 (-1, 0, 1), 왼쪽·오른쪽 벽에서 튕김 */
	int dy;          /* 공의 진행 방향 (+1 아래로, -1 위로) */
	int paddle[2];   /* [0] 아래(1P), [1] 위(CPU 또는 2P), 패들 맨 왼쪽 x */
	int lives[2];
	int winner;      /* 0 아래(1P), 1 위(CPU 또는 2P) */
	int frames;      /* 경기 시간 (첫 서브부터 센 프레임 수) */
	int countdown;
	int msg;         /* 결과 화면 남은 프레임 */
	int beep;        /* 부저를 켤 남은 프레임 */
	int tick;
	int pause;       /* 실점 뒤 잠깐 멈추는 남은 프레임 */
	int serve_dy;    /* 멈춤이 끝나면 서브할 방향 */
	int cpu_err;     /* 이번 공에서 CPU 가 빗나갈 칸 수 */
	int cpu_tick;
	int cpu_target;  /* 이번 공에서 CPU 패들 가운데가 갈 x (공이 CPU 쪽으로 출발할 때 정함) */
	int cpu_ask;     /* 3단계 계산 요청 번호. 늘어나면 main 이 AI 스레드에 넘김 */
	char name[4];    /* 이니셜 3글자 */
	int name_pos;
	int rank;        /* 이번 기록의 순위, 0 = 순위권 밖 */
	int need_save;   /* 랭킹이 바뀌어 파일에 써야 함 (main 이 확인하고 비움) */
};

/* ---------- 규칙 (game.c) ---------- */

/* 한 프레임 진행. delta, press 는 [0] 1P, [1] 2P 의 이번 프레임 입력 */
void logic_tick(struct game *s, struct rank_table *rk, const int *delta, const int *press);

/* 공을 좌우로 한 칸. 벽에 닿으면 튕김 (CPU 판단도 같은 규칙을 쓰려고 공개) */
void step_x(int *x, int *dx);

/* ---------- CPU 판단 (ai.c): 위로 오는 공을 받을 때 패들 가운데가 갈 x 를 돌려줌 ---------- */

/* 2단계: 사람 패들에서 가장 먼 곳으로 보내는 칸으로 받음 */
int ai_aim(const struct game *s);

/* 3단계: 칸마다 앞으로의 랠리를 sims 번 시뮬레이션해 승률이 가장 높은 칸으로 받음
 * seed: rand_r 용 (스레드마다 따로) */
int ai_search(const struct game *s, unsigned *seed);

/* ---------- 화면 내용 (view.c): 버퍼만 채우고 장치에는 쓰지 않음 ---------- */

/* bmp: MATRIX_BYTES(48) 바이트 */
void build_bitmap(const struct game *s, unsigned char *bmp);

/* buf: 33바이트 (1행 16 + 2행 16 + '\0') */
void build_lcd(const struct game *s, char *buf);

/* 경기 중에만 켬: 왼쪽 LED 5개 = 1P 목숨, 오른쪽 5개 = CPU 또는 2P 목숨 */
unsigned short build_led(const struct game *s);

#endif /* GAME_H */
