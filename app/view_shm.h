/*
 * view_shm.h — 게임(pong)과 HDMI 뷰어(pong_view)가 함께 보는 공유 메모리
 *
 * 게임 프로세스가 매 프레임 struct game 을 여기에 복사해 두고,
 * 뷰어 프로세스는 읽기만 한다. 파일은 /dev/shm/pong_view 에 생긴다.
 *
 * 왜 스레드가 아니라 별도 프로세스인가
 *   - 뷰어가 죽거나 HDMI 가 없어 그래픽 초기화에 실패해도 게임 프로세스는 그대로 돈다.
 *     (같은 프로세스의 스레드가 죽으면 프로세스 전체가 함께 죽는다)
 *   - 게임은 뷰어를 기다리지 않는다. 쓰기만 하고 바로 다음 프레임으로 간다.
 *
 * 동기화: seqlock
 *   쓰는 쪽: seq 를 홀수로 → 복사 → seq 를 짝수로
 *   읽는 쪽: seq 가 짝수일 때 복사하고, 복사 전후 seq 가 같으면 성공 (다르면 다시)
 *   잠금이 없어서 게임 쪽은 절대 막히지 않는다.
 */
#ifndef VIEW_SHM_H
#define VIEW_SHM_H

#include <stdint.h>
#include "game.h"

#define VIEW_SHM_NAME  "/pong_view"
#define VIEW_SHM_MAGIC 0x504F4E47u   /* 'PONG' */

struct view_shm {
	uint32_t magic;
	uint32_t game_size;   /* sizeof(struct game): 게임과 뷰어가 같은 game.h 로 빌드됐는지 확인 */
	uint32_t seq;         /* seqlock 번호 (홀수 = 쓰는 중) */
	uint32_t frame_no;    /* 게임이 쓴 프레임 수: 멈춰 있으면 게임이 꺼진 것 */
	struct game game;
};

/* ---------- 게임 쪽 ---------- */

/* 공유 메모리를 만든다. 실패하면 NULL (게임은 뷰어 없이 계속 진행하면 됨)
 * 다른 프로그램이 이미 쓰고 있으면 NULL 이고 errno = EBUSY */
struct view_shm *view_shm_create(void);

/* 게임 상태를 공유 메모리에 복사 (p 가 NULL 이면 아무것도 안 함) */
void view_shm_publish(struct view_shm *p, const struct game *g);

/* ---------- 뷰어 쪽 ---------- */

/* 이미 있는 공유 메모리에 읽기 전용으로 붙는다. 없거나 버전이 다르면 NULL */
const struct view_shm *view_shm_attach(void);

/* 최신 상태를 out 에 복사. 성공 1, 실패 0 (실패하면 이전 화면을 그대로 쓰면 됨) */
int view_shm_read(const struct view_shm *p, struct game *out, uint32_t *frame_no);

#endif /* VIEW_SHM_H */
