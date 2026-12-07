/*
 * pong_dev.h — 드라이버와 응용 프로그램이 함께 쓰는 약속
 *
 * 커널 드라이버(drivers/)와 응용 프로그램(app/)이 모두 #include 한다.
 * 이 파일을 바꾸면 세 사람의 코드가 모두 영향을 받으므로, 바꿀 때는 셋이 같이 확인한다.
 * 값은 M1(12/3)에서 확정한다. 아래는 초안이다.
 */
#ifndef PONG_DEV_H
#define PONG_DEV_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <stdint.h>
typedef int32_t __s32;
typedef uint8_t __u8;
typedef uint16_t __u16;
#endif

/* ---------- 장치 파일 (요구사항 2.2 표와 같게) ---------- */
#define MATRIX_MAJOR   240   /* /dev/matrix (드라이버는 자동 배정으로 바꿔서 이 값을 안 씀) */
#define ROTARY_MAJOR   241   /* /dev/rotary0, /dev/rotary1  */
#define BUTTON_MAJOR   242   /* /dev/button0, /dev/button1  */
#define LED_MAJOR      243   /* /dev/led                    */
#define BUZZER_MAJOR   244   /* /dev/buzzer                 */
#define LCD_MAJOR      245   /* /dev/lcd                    */

#define DEV_MATRIX     "/dev/matrix"
#define DEV_ROTARY0    "/dev/rotary0"
#define DEV_ROTARY1    "/dev/rotary1"
#define DEV_BUTTON0    "/dev/button0"
#define DEV_BUTTON1    "/dev/button1"
#define DEV_LED        "/dev/led"
#define DEV_BUZZER     "/dev/buzzer"
#define DEV_LCD        "/dev/lcd"

/* ---------- 매트릭스: write() 로 비트맵 전송 ---------- */
#define MATRIX_COLS    24
#define MATRIX_ROWS    16
#define MATRIX_BYTES   (MATRIX_COLS * MATRIX_ROWS / 8)   /* 48 */
#define MATRIX_ROW_BYTES (MATRIX_COLS / 8)               /* 한 행 = 3바이트 */
/*
 * 비트 순서 (확정): 행 우선, 한 행에 3바이트, 각 바이트는 MSB 가 왼쪽
 *   (x, y) 칸 = bmp[y * MATRIX_ROW_BYTES + x / 8] 의 (0x80 >> (x % 8)) 비트
 *   x = 0(왼쪽) ~ 23(오른쪽), y = 0(위) ~ 15(아래), 1 = 켜짐
 *   예) bmp[0] = 0x80 이면 맨 왼쪽 위 한 칸만 켜짐
 * write() 로 48바이트보다 적게 보내면 나머지는 꺼진 칸으로 처리함
 */
#define MATRIX_MAGIC   'M'
#define MATRIX_CLEAR   _IO(MATRIX_MAGIC, 0)   /* 화면 전체 끄기 */

/* ---------- 로터리: read() 로 회전량 받기 ---------- */
struct rotary_data {
	__s32 delta;           /* 마지막 read 이후 회전량 (+ 시계, - 반시계) */
	__s32 pressed;         /* 마지막 read 이후 노브를 누른 횟수 (0 = 안 누름) */
};

/* ---------- 버튼: 따로 달지 않음 ----------
 * 버튼 자리가 없어서 로터리 누름(SW)으로 대신한다.
 * 누름은 /dev/rotary0, rotary1 의 struct rotary_data.pressed 로 받는다.
 * BUTTON_MAJOR, DEV_BUTTON0/1 은 쓰지 않는다. */

/* ---------- LED: write() 로 2바이트 = 10비트 ---------- */
/* bit0~4 = 왼쪽 5개, bit5~9 = 오른쪽 5개 */

/* ---------- 부저: ioctl ---------- */
#define BUZZER_MAGIC   'B'
#define BUZZER_ON      _IO(BUZZER_MAGIC, 0)
#define BUZZER_OFF     _IO(BUZZER_MAGIC, 1)

/* ---------- LCD: ioctl + write() ---------- */
#define LCD_MAGIC      'L'
#define LCD_CLEAR      _IO(LCD_MAGIC, 0)
/*
 * 글자는 write() 로 32바이트를 보낸다 (교수님 실습 lcd.c 방식)
 *   buf[0~15] = 1행, buf[16~31] = 2행. 32바이트보다 적게 보내면 나머지는 공백
 *   예) write(fd, "SCORE:  12      LEVEL: 3        ", 32);
 */

#endif /* PONG_DEV_H */
