/*
 * bridge.c — 개발용: 라즈베리 파이의 게임 상태를 와이파이로 노트북에 보내 주는 프로그램
 *
 * 파이에서 돌아가는 진짜 게임(pong)의 상태를 노트북의 pong_view 로 볼 수 있게 한다.
 * 발표 때는 쓰지 않는다 (발표에서는 pong_view 를 파이에서 직접 실행).
 *
 *   파이:   pong → /dev/shm/pong_view → [pong_bridge send] ──UDP──┐
 *   노트북:                                                        ▼
 *           pong_view ← /dev/shm/pong_view ← [pong_bridge recv] ◄──┘
 *
 * 사용법
 *   노트북: ./pong_bridge recv [포트]            (기본 포트 5555)
 *   파이:   ./pong_bridge send <노트북 IP> [포트]
 *
 * 보내는 것은 struct game 을 그대로 복사한 바이트다.
 * 파이 4(arm64)와 일반 노트북(x86_64)은 둘 다 리틀 엔디언이고 int 가 4바이트라 그대로 맞는다.
 * 혹시 몰라 크기와 표시값(magic)이 다르면 버린다.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "view_shm.h"

#define DEFAULT_PORT 5555

struct packet {
	uint32_t magic;       /* VIEW_SHM_MAGIC */
	uint32_t game_size;   /* sizeof(struct game) */
	uint32_t frame_no;    /* 파이 쪽 게임 프레임 번호 */
	struct game game;
};

static double now_sec(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* ---------- 파이: 공유 메모리를 읽어 노트북으로 보냄 ---------- */
static int run_send(const char *ip, int port)
{
	const struct view_shm *shm = NULL;
	struct sockaddr_in to;
	struct packet pk;
	uint32_t fn, last_fn = 0;
	double last_print = 0.0;
	unsigned long sent = 0;
	int sock = socket(AF_INET, SOCK_DGRAM, 0);

	if (sock < 0) {
		perror("socket");
		return 1;
	}
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(port);
	if (inet_pton(AF_INET, ip, &to.sin_addr) != 1) {
		fprintf(stderr, "IP 주소가 잘못됨: %s\n", ip);
		return 1;
	}
	printf("보내는 곳: %s:%d (Ctrl+C 로 끝)\n", ip, port);

	for (;;) {
		if (!shm) {
			shm = view_shm_attach();
			if (!shm) {
				printf("게임(pong)을 기다리는 중...\n");
				sleep(1);
				continue;
			}
			printf("게임에 연결됨\n");
		}
		/* 게임이 새 프레임을 쓸 때만 보냄 (약 60번/초) */
		if (view_shm_read(shm, &pk.game, &fn) && fn != last_fn) {
			last_fn = fn;
			pk.magic = VIEW_SHM_MAGIC;
			pk.game_size = sizeof(struct game);
			pk.frame_no = fn;
			if (sendto(sock, &pk, sizeof(pk), 0, (struct sockaddr *)&to, sizeof(to)) < 0)
				perror("sendto");
			else
				sent++;
		}
		if (now_sec() - last_print > 5.0) {
			last_print = now_sec();
			printf("보낸 프레임 %lu개\n", sent);
		}
		usleep(4000);   /* 4ms 마다 확인 (게임은 16ms 마다 씀) */
	}
	return 0;
}

/* ---------- 노트북: 받아서 노트북의 공유 메모리에 씀 ---------- */
static int run_recv(int port)
{
	struct view_shm *shm = view_shm_create();
	struct sockaddr_in addr, from;
	struct timeval tv = { 1, 0 };   /* 1초 동안 안 오면 한 번 깨어남 */
	struct packet pk;
	char from_ip[INET_ADDRSTRLEN] = "";
	int connected = 0;
	int sock = socket(AF_INET, SOCK_DGRAM, 0);

	if (!shm) {
		perror("공유 메모리 만들기 실패 (pong_mock 이 켜져 있으면 pkill pong_mock 으로 끄세요)");
		return 1;
	}
	if (sock < 0) {
		perror("socket");
		return 1;
	}
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	addr.sin_port = htons(port);
	if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		perror("bind (포트가 이미 쓰이고 있음?)");
		return 1;
	}
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	printf("포트 %d 에서 파이를 기다리는 중... (Ctrl+C 로 끝)\n", port);

	for (;;) {
		socklen_t len = sizeof(from);
		ssize_t n = recvfrom(sock, &pk, sizeof(pk), 0, (struct sockaddr *)&from, &len);

		if (n < 0) {
			if (connected && (errno == EAGAIN || errno == EWOULDBLOCK)) {
				printf("파이에서 데이터가 안 옴 (게임이나 pong_bridge send 가 꺼졌는지 확인)\n");
				connected = 0;
			}
			continue;
		}
		if (n != (ssize_t)sizeof(pk) || pk.magic != VIEW_SHM_MAGIC ||
		    pk.game_size != sizeof(struct game)) {
			fprintf(stderr, "형식이 다른 데이터를 버림 (파이와 노트북의 game.h 가 같은지 확인)\n");
			continue;
		}
		if (!connected) {
			inet_ntop(AF_INET, &from.sin_addr, from_ip, sizeof(from_ip));
			printf("파이(%s)에서 받는 중\n", from_ip);
			connected = 1;
		}
		view_shm_publish(shm, &pk.game);
	}
	return 0;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);   /* 상태 메시지를 바로바로 출력 */

	if (argc >= 2 && strcmp(argv[1], "recv") == 0)
		return run_recv(argc >= 3 ? atoi(argv[2]) : DEFAULT_PORT);
	if (argc >= 3 && strcmp(argv[1], "send") == 0)
		return run_send(argv[2], argc >= 4 ? atoi(argv[3]) : DEFAULT_PORT);

	fprintf(stderr, "사용법:\n"
		"  노트북: %s recv [포트]\n"
		"  파이:   %s send <노트북 IP> [포트]\n"
		"  (기본 포트 %d)\n", argv[0], argv[0], DEFAULT_PORT);
	return 1;
}
