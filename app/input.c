/*
 * input.c — 입력 스레드: 약 1ms 마다 로터리 2개를 읽어 shared 에 쌓음
 */
#include <unistd.h>
#include "pong_dev.h"
#include "shared.h"

void *input_thread(void *arg)
{
	struct shared *sh = arg;
	struct rotary_data rd;
	int i;

	while (running) {
		int delta[2] = { 0, 0 }, press[2] = { 0, 0 };

		for (i = 0; i < 2; i++) {
			if (read(sh->dev.rot[i], &rd, sizeof(rd)) == sizeof(rd)) {
				delta[i] = rd.delta;
				press[i] = rd.pressed;
			}
		}

		if (delta[0] || delta[1] || press[0] || press[1]) {
			pthread_mutex_lock(&sh->lock);
			for (i = 0; i < 2; i++) {
				sh->in_delta[i] += delta[i];
				sh->in_press[i] += press[i];
			}
			pthread_mutex_unlock(&sh->lock);
		}
		usleep(1000);
	}
	return NULL;
}
