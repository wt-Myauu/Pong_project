/*
 * input.c — 입력 스레드 (담당: 김준식)  요구사항 F-01, F-03, F-06, N-02
 *
 * /dev/rotary0, /dev/rotary1 에서 회전량, /dev/button0, /dev/button1 에서 누름을 읽어
 * g_state.rotary_delta / button_pressed 에 더해 둔다. 로직 스레드가 가져가며 0 으로 비운다.
 */
#include <fcntl.h>
#include <unistd.h>
#include "state.h"
#include "threads.h"

void *input_thread(void *arg)
{
	(void)arg;
	/* TODO: 장치 4개 open */

	while (g_running) {
		/* TODO: 로터리 read → struct rotary_data
		 *       버튼 read → 눌림 감지 (누르는 순간 한 번만)
		 */
		pthread_mutex_lock(&g_lock);
		/* TODO: g_state.rotary_delta[i] += delta; g_state.button_pressed[i] = 1; */
		pthread_mutex_unlock(&g_lock);

		usleep(1000);   /* 약 1ms (N-02) */
	}

	/* TODO: close */
	return NULL;
}
