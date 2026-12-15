/*
 * bridge.c — 개발용: 라즈베리 파이의 게임 상태를 와이파이로 노트북에 보내 주는 프로그램
 *
 * [왜 필요한가]
 *   파이에서 진짜 게임(pong)을 돌리면서, 화면은 노트북의 pong_view 로 보고 싶을 때 쓴다.
 *   발표 때는 쓰지 않는다 (발표에서는 pong_view 를 파이에서 직접 실행).
 *
 * [동작 그림]
 *   파이:   pong → 칠판(/dev/shm/pong_view) → [pong_bridge send] ──와이파이(UDP)──┐
 *   노트북:                                                                     ▼
 *           pong_view ← 칠판(/dev/shm/pong_view) ← [pong_bridge recv] ◄───────────┘
 *
 *   파이 쪽 칠판 내용을 그대로 노트북 쪽 칠판에 옮겨 적어 주는 "택배" 역할이다.
 *   UDP 는 받았는지 확인하지 않고 그냥 던지는 빠른 전송 방식이다.
 *   한두 장면이 빠져도 바로 다음 장면이 오므로 화면 보기에는 문제가 없다.
 *
 * [사용법]
 *   노트북: ./pong_bridge recv [포트]            (기본 포트 5555)
 *   파이:   ./pong_bridge send <노트북 IP> [포트]
 *
 * [보내는 내용]
 *   게임 상태(struct game)를 메모리에 있는 그대로 복사해서 보낸다.
 *   파이 4(arm64)와 일반 노트북(x86_64)은 숫자를 저장하는 순서(리틀 엔디언)와
 *   int 크기(4바이트)가 같아서 그대로 맞는다.
 *   혹시 몰라 크기나 표시값(magic)이 다른 데이터가 오면 버린다.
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

/* 와이파이로 한 번에 보내는 꾸러미 */
struct packet {
	uint32_t magic;       /* 표시값 VIEW_SHM_MAGIC ('PONG'): 우리 프로그램이 보낸 게 맞는지 확인용 */
	uint32_t game_size;   /* sizeof(struct game): 양쪽 game.h 가 같은지 확인용 */
	uint32_t frame_no;    /* 파이 쪽 게임 프레임 번호 */
	struct game game;     /* 게임 상태 전체 */
};

/* 지금 시각(초). 상태 메시지를 5초마다 찍는 데 씀 */
static double now_sec(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* ================= 파이 쪽: 칠판을 읽어서 노트북으로 보냄 ================= */
static int run_send(const char *ip, int port)
{
	const struct view_shm *board = NULL;   /* 게임이 적는 칠판. 아직 연결 전이면 NULL */
	struct sockaddr_in to;                 /* 받는 곳(노트북)의 주소 */
	struct packet pkt;
	uint32_t frame_no, last_frame_no = 0;
	double last_print = 0.0;
	unsigned long sent = 0;                /* 지금까지 보낸 장면 수 */
	int sock = socket(AF_INET, SOCK_DGRAM, 0);   /* UDP 통신 창구 열기 */

	if (sock < 0) {
		perror("socket");
		return 1;
	}
	/* 받는 곳 주소 채우기: IPv4, 포트 번호, 노트북 IP */
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(port);
	if (inet_pton(AF_INET, ip, &to.sin_addr) != 1) {
		fprintf(stderr, "IP 주소가 잘못됨: %s\n", ip);
		return 1;
	}
	printf("보내는 곳: %s:%d (Ctrl+C 로 끝)\n", ip, port);

	for (;;) {
		/* 게임이 아직 안 켜졌으면 1초마다 다시 연결해 봄 */
		if (!board) {
			board = view_shm_attach();
			if (!board) {
				printf("게임(pong)을 기다리는 중...\n");
				sleep(1);
				continue;
			}
			printf("게임에 연결됨\n");
		}
		/* 게임이 새 장면을 적었을 때만 보냄 (약 60번/초) */
		if (view_shm_read(board, &pkt.game, &frame_no) && frame_no != last_frame_no) {
			last_frame_no = frame_no;
			pkt.magic = VIEW_SHM_MAGIC;
			pkt.game_size = sizeof(struct game);
			pkt.frame_no = frame_no;
			if (sendto(sock, &pkt, sizeof(pkt), 0, (struct sockaddr *)&to, sizeof(to)) < 0)
				perror("sendto");
			else
				sent++;
		}
		/* 5초마다 잘 보내고 있는지 알려 줌 */
		if (now_sec() - last_print > 5.0) {
			last_print = now_sec();
			printf("보낸 프레임 %lu개\n", sent);
		}
		usleep(4000);   /* 4ms 마다 확인 (게임은 16ms 마다 적으므로 놓치지 않음) */
	}
	return 0;
}

/* ================= 노트북 쪽: 받아서 노트북의 칠판에 적음 ================= */
static int run_recv(int port)
{
	struct view_shm *board = view_shm_create();   /* 노트북 쪽 칠판 만들기 (pong_view 가 이걸 읽음) */
	struct sockaddr_in addr, from;               /* addr: 내가 기다릴 주소, from: 보낸 쪽(파이) 주소 */
	struct timeval tv = { 1, 0 };                /* 1초 동안 아무것도 안 오면 한 번 깨어남 */
	struct packet pkt;
	char from_ip[INET_ADDRSTRLEN] = "";
	int connected = 0;                           /* 지금 파이에서 데이터가 오고 있으면 1 */
	int sock = socket(AF_INET, SOCK_DGRAM, 0);   /* UDP 통신 창구 열기 */

	if (!board) {
		perror("공유 메모리 만들기 실패 (pong_mock 이 켜져 있으면 pkill pong_mock 으로 끄세요)");
		return 1;
	}
	if (sock < 0) {
		perror("socket");
		return 1;
	}
	/* 이 컴퓨터의 모든 네트워크에서, 정한 포트 번호로 오는 데이터를 받겠다고 등록 */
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
		ssize_t n = recvfrom(sock, &pkt, sizeof(pkt), 0, (struct sockaddr *)&from, &len);

		/* 1초 동안 아무것도 안 옴 */
		if (n < 0) {
			if (connected && (errno == EAGAIN || errno == EWOULDBLOCK)) {
				printf("파이에서 데이터가 안 옴 (게임이나 pong_bridge send 가 꺼졌는지 확인)\n");
				connected = 0;
			}
			continue;
		}
		/* 크기·표시값이 다르면 우리 꾸러미가 아니거나 game.h 가 다른 것 → 버림 */
		if (n != (ssize_t)sizeof(pkt) || pkt.magic != VIEW_SHM_MAGIC ||
		    pkt.game_size != sizeof(struct game)) {
			fprintf(stderr, "형식이 다른 데이터를 버림 (파이와 노트북의 game.h 가 같은지 확인)\n");
			continue;
		}
		if (!connected) {
			inet_ntop(AF_INET, &from.sin_addr, from_ip, sizeof(from_ip));
			printf("파이(%s)에서 받는 중\n", from_ip);
			connected = 1;
		}
		view_shm_publish(board, &pkt.game);   /* 받은 장면을 칠판에 적음 → pong_view 가 그림 */
	}
	return 0;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);   /* 상태 메시지를 줄 단위로 바로바로 출력 */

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
