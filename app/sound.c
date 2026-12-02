/*
 * sound.c — 사운드 스레드 (담당: 이유찬)  요구사항 F-02, F-05, F-17
 *
 * 평소에는 조건 변수에서 잠들어 있다가, 로직 스레드가 g_state.sound 를 채우고
 * pthread_cond_signal 하면 깨어나 부저 패턴을 연주한다.
 * 연주(usleep) 는 잠금 밖에서 하므로 게임은 멈추지 않는다 (N-03).
 */
#include <fcntl.h>
#include <unistd.h>
#include "state.h"
#include "threads.h"

static void play(SoundEvent ev)
{
	/* TODO: 이벤트마다 다른 패턴 (액티브 부저라 음 높이 대신 길이·횟수로 구분)
	 *   EV_COUNTDOWN : 삑 (짧게 1번)
	 *   EV_HIT       : 틱 (아주 짧게)
	 *   EV_MISS      : 삐- (길게)
	 *   EV_LEVELUP   : 삑삑 (2번)
	 *   EV_GAMEOVER  : 삐-삐-삐-
	 *   EV_NEWRECORD : 삑삑삑삑 (F-17)
	 * ioctl(fd, BUZZER_ON); usleep(...); ioctl(fd, BUZZER_OFF);
	 */
	(void)ev;
}

void *sound_thread(void *arg)
{
	SoundEvent ev;

	(void)arg;
	/* TODO: /dev/buzzer open */

	while (g_running) {
		pthread_mutex_lock(&g_lock);
		while (g_state.sound == EV_NONE && g_running)
			pthread_cond_wait(&g_sound_cond, &g_lock);
		ev = g_state.sound;
		g_state.sound = EV_NONE;
		pthread_mutex_unlock(&g_lock);

		if (ev != EV_NONE)
			play(ev);
	}

	/* TODO: close */
	return NULL;
}
