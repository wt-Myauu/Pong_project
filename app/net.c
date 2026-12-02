/*
 * net.c — 네트워크 스레드 (담당: 김유현)  요구사항 F-18~F-20, N-03, N-09, N-10
 *
 * 작은 HTTP 서버 (포트 8080)
 *   GET /       → 관전 페이지 (web/index.html 을 xxd -i 로 넣은 배열)
 *   GET /state  → g_state 를 JSON 으로 (형식은 web/README.md)
 *   GET /rank   → 랭킹
 * accept → 요청 읽기 → 응답 → close 를 차례로 반복한다 (접속마다 스레드를 만들지 않음).
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "state.h"
#include "rank.h"
#include "threads.h"

#define NET_PORT    8080
#define REQ_MAX     1024   /* 요청 길이 제한 (N-10) */

/* GameState → JSON 문자열 */
static int state_to_json(const GameState *s, char *buf, size_t len)
{
	/* TODO: web/README.md 형식대로 snprintf */
	(void)s;
	return snprintf(buf, len, "{}");
}

void *net_thread(void *arg)
{
	GameState snap;
	char json[512];

	(void)arg;
	/* TODO: socket, setsockopt(SO_REUSEADDR), bind(NET_PORT), listen */

	while (g_running) {
		/* TODO: cli = accept(...);  SO_RCVTIMEO 1초 설정 */
		/* TODO: read(cli, req, REQ_MAX - 1); GET 이 아니면 400 (N-10) */

		pthread_mutex_lock(&g_lock);
		snap = g_state;                 /* 잠금 안에서는 복사만 */
		pthread_mutex_unlock(&g_lock);

		state_to_json(&snap, json, sizeof(json));
		/* TODO: 요청 경로에 따라 HTML / JSON / 랭킹 응답, close(cli) */

		sleep(1);   /* TODO: accept 를 넣으면 지우기 (지금은 빈 루프가 CPU 를 먹지 않게) */
	}

	/* TODO: close(srv) */
	return NULL;
}
