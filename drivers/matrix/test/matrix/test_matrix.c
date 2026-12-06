/*
 * test_matrix.c — /dev/matrix 드라이버 단독 테스트 프로그램 (담당: 김유현)
 *
 * 사용법 (드라이버를 insmod 한 뒤, sudo 로 실행)
 *   sudo ./test_matrix all        모든 칸 켜기 (죽은 LED, 밝기 확인)
 *   sudo ./test_matrix rows       행을 위에서부터 하나씩 켜기 (행 배선 확인)
 *   sudo ./test_matrix cols       열을 왼쪽부터 하나씩 켜기 (열 배선 확인)
 *   sudo ./test_matrix corner     네 모서리와 왼쪽 위 화살표 (화면 방향 확인)
 *   sudo ./test_matrix border     테두리만 켜기
 *   sudo ./test_matrix checker    체크무늬 (이웃 칸 합선 확인)
 *   sudo ./test_matrix dot X Y    (X, Y) 한 칸만 켜기
 *   sudo ./test_matrix ball       공이 튀어 다니는 데모 (Ctrl+C 로 종료)
 *   sudo ./test_matrix clear      ioctl(MATRIX_CLEAR)로 화면 끄기
 *
 * 비트 순서: 행 우선, 한 행 3바이트, 각 바이트는 MSB 가 왼쪽 칸 (드라이버와 같은 약속)
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/*
 * 드라이버와 맞춰야 하는 값을 pong_dev.h 없이 여기에 직접 적었음.
 * 드라이버(matrix.c, matrix_single.c)나 pong_dev.h 의 값이 바뀌면 여기도 같이 고쳐야 함.
 */
#define DEV_MATRIX       "/dev/matrix"   //장치 파일
#define MATRIX_COLS      24              //가로 칸 수
#define MATRIX_ROWS      16              //세로 칸 수
#define MATRIX_ROW_BYTES (MATRIX_COLS / 8)                 //한 행 = 3바이트
#define MATRIX_BYTES     (MATRIX_COLS * MATRIX_ROWS / 8)   //전체 = 48바이트
#define MATRIX_MAGIC     'M'
#define MATRIX_CLEAR     _IO(MATRIX_MAGIC, 0)              //화면 전체 끄기 ioctl

/* 매트릭스 1개로 테스트할 때는 ../single/test_matrix_single.c 를 씀 */

#define W MATRIX_COLS   //24
#define H MATRIX_ROWS   //16

static int fd;
static unsigned char bmp[MATRIX_BYTES];

/* (x, y) 칸을 켜는 코드. 행 우선, 한 행 3바이트, MSB = 왼쪽 */
static void set_pixel(int x, int y)
{
	if (x < 0 || x >= MATRIX_COLS || y < 0 || y >= MATRIX_ROWS)
		return;
	bmp[y * MATRIX_ROW_BYTES + x / 8] |= (0x80 >> (x % 8));
}

/* 지금 bmp 를 드라이버로 보내는 코드 */
static void show(void)
{
	if (write(fd, bmp, MATRIX_BYTES) != MATRIX_BYTES)
		perror("write");
}

static void clear_bmp(void)
{
	memset(bmp, 0, sizeof(bmp));
}

static void pattern_all(void)
{
	int x, y;

	clear_bmp();
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++)
			set_pixel(x, y);
	show();
}

/* 행을 하나씩 0.3초 간격으로 켜는 코드. 순서가 꼬이면 행 배선이 잘못된 것 */
static void pattern_rows(void)
{
	int x, y;

	for (y = 0; y < H; y++) {
		clear_bmp();
		for (x = 0; x < W; x++)
			set_pixel(x, y);
		show();
		printf("row %d\n", y);
		usleep(300000);
	}
}

/* 열을 하나씩 0.2초 간격으로 켜는 코드. 순서가 꼬이면 열 배선이 잘못된 것 */
static void pattern_cols(void)
{
	int x, y;

	for (x = 0; x < W; x++) {
		clear_bmp();
		for (y = 0; y < H; y++)
			set_pixel(x, y);
		show();
		printf("col %d\n", x);
		usleep(200000);
	}
}

/* 네 모서리 한 칸씩 + 왼쪽 위에 짧은 가로/세로 막대. 화면이 뒤집혔는지 확인하는 코드 */
static void pattern_corner(void)
{
	clear_bmp();
	set_pixel(0, 0);
	set_pixel(1, 0);
	set_pixel(2, 0);   //왼쪽 위에서 오른쪽으로 3칸
	set_pixel(0, 1);   //왼쪽 위에서 아래로 2칸
	set_pixel(W - 1, 0);
	set_pixel(0, H - 1);
	set_pixel(W - 1, H - 1);
	show();
}

static void pattern_border(void)
{
	int x, y;

	clear_bmp();
	for (x = 0; x < W; x++) {
		set_pixel(x, 0);
		set_pixel(x, H - 1);
	}
	for (y = 0; y < H; y++) {
		set_pixel(0, y);
		set_pixel(W - 1, y);
	}
	show();
}

static void pattern_checker(void)
{
	int x, y;

	clear_bmp();
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++)
			if ((x + y) % 2 == 0)
				set_pixel(x, y);
	show();
}

/* 공 하나가 벽에 튕기며 움직이고, 양쪽 끝에 패들이 공을 따라다니는 데모 */
static void pattern_ball(void)
{
	int bx = 1, by = H / 2, dx = 1, dy = 1;
	int pad = 3;   //패들 길이
	int py, i;

	for (;;) {
		clear_bmp();

		py = by - pad / 2;   //패들이 공의 높이를 따라감
		if (py < 0)
			py = 0;
		if (py > H - pad)
			py = H - pad;
		for (i = 0; i < pad; i++) {
			set_pixel(0, py + i);       //왼쪽 패들
			set_pixel(W - 1, py + i);   //오른쪽 패들
		}
		set_pixel(bx, by);
		show();

		bx += dx;
		by += dy;
		if (bx <= 1 || bx >= W - 2)
			dx = -dx;
		if (by <= 0 || by >= H - 1)
			dy = -dy;

		usleep(60000);
	}
}

int main(int argc, char *argv[])
{
	if (argc < 2) {
		fprintf(stderr, "usage: %s all|rows|cols|corner|border|checker|dot X Y|ball|clear\n", argv[0]);
		return 1;
	}

	fd = open(DEV_MATRIX, O_WRONLY);
	if (fd < 0) {
		perror(DEV_MATRIX);
		return 1;
	}

	if (strcmp(argv[1], "all") == 0) {
		pattern_all();
	} else if (strcmp(argv[1], "rows") == 0) {
		pattern_rows();
	} else if (strcmp(argv[1], "cols") == 0) {
		pattern_cols();
	} else if (strcmp(argv[1], "corner") == 0) {
		pattern_corner();
	} else if (strcmp(argv[1], "border") == 0) {
		pattern_border();
	} else if (strcmp(argv[1], "checker") == 0) {
		pattern_checker();
	} else if (strcmp(argv[1], "dot") == 0 && argc >= 4) {
		clear_bmp();
		set_pixel(atoi(argv[2]), atoi(argv[3]));
		show();
	} else if (strcmp(argv[1], "ball") == 0) {
		pattern_ball();
	} else if (strcmp(argv[1], "clear") == 0) {
		if (ioctl(fd, MATRIX_CLEAR) < 0)
			perror("ioctl");
	} else {
		fprintf(stderr, "unknown pattern: %s\n", argv[1]);
		close(fd);
		return 1;
	}

	/* 화면은 드라이버가 계속 스캔하므로, 프로그램이 끝나도 마지막 그림이 남아 있음 */
	close(fd);
	return 0;
}
