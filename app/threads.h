/*
 * threads.h — 스레드 함수 선언
 */
#ifndef THREADS_H
#define THREADS_H

void *input_thread(void *arg);    /* input.c   (김준식) */
void *display_thread(void *arg);  /* display.c (김유현) */
void *sound_thread(void *arg);    /* sound.c   (이유찬) */
void *net_thread(void *arg);      /* net.c     (김유현) */

#endif /* THREADS_H */
