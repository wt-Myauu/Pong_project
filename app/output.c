/*
 * output.c — 출력 스레드: 약 16ms 마다 게임 상태를 복사해 장치에 씀
 */
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "pong_dev.h"
#include "shared.h"

/* 화면 갱신은 한 번 실패해도 다음 프레임에 다시 쓰므로 결과는 무시 */
static void dev_write(int fd, const void *buf, size_t len)
{
	ssize_t r = write(fd, buf, len);

	(void)r;
}

void *output_thread(void *arg)
{
	struct shared *sh = arg;
	struct game snap;
	unsigned char bmp[MATRIX_BYTES];
	char lcd[33], old_lcd[33] = "";
	unsigned short led, old_led = 0xffff;
	int old_beep = 0;

	ioctl(sh->dev.lcd, LCD_CLEAR);

	while (running) {
		pthread_mutex_lock(&sh->lock);
		snap = sh->game;
		pthread_mutex_unlock(&sh->lock);

		build_bitmap(&snap, bmp);
		build_lcd(&snap, lcd);
		led = build_led(&snap);

		dev_write(sh->dev.matrix, bmp, MATRIX_BYTES);

		/* LCD 와 LED 는 느려서 바뀔 때만 씀 */
		if (strcmp(lcd, old_lcd) != 0) {
			dev_write(sh->dev.lcd, lcd, 32);
			strcpy(old_lcd, lcd);
		}
		if (led != old_led) {
			dev_write(sh->dev.led, &led, 2);
			old_led = led;
		}
		if ((snap.beep > 0) != old_beep) {
			old_beep = snap.beep > 0;
			ioctl(sh->dev.buzzer, old_beep ? BUZZER_ON : BUZZER_OFF);
		}

		usleep(FRAME_MS * 1000);
	}

	/* 끝날 때 장치를 모두 끔 */
	led = 0;
	ioctl(sh->dev.matrix, MATRIX_CLEAR);
	dev_write(sh->dev.led, &led, 2);
	ioctl(sh->dev.lcd, LCD_CLEAR);
	ioctl(sh->dev.buzzer, BUZZER_OFF);
	return NULL;
}
