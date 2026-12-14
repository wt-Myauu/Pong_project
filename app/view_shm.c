/*
 * view_shm.c — 공유 메모리 만들기·붙기, seqlock 쓰기·읽기
 */
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "view_shm.h"

struct view_shm *view_shm_create(void)
{
	struct view_shm *p;
	int fd = shm_open(VIEW_SHM_NAME, O_CREAT | O_RDWR, 0644);

	if (fd < 0)
		return NULL;
	if (ftruncate(fd, sizeof(*p)) < 0) {
		close(fd);
		return NULL;
	}
	p = mmap(NULL, sizeof(*p), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);   /* mmap 한 뒤에는 fd 를 닫아도 매핑은 유지됨 */
	if (p == MAP_FAILED)
		return NULL;

	memset(p, 0, sizeof(*p));
	p->game_size = sizeof(struct game);
	__atomic_store_n(&p->magic, VIEW_SHM_MAGIC, __ATOMIC_RELEASE);
	return p;
}

void view_shm_publish(struct view_shm *p, const struct game *g)
{
	uint32_t s;

	if (!p)
		return;
	s = p->seq;
	__atomic_store_n(&p->seq, s + 1, __ATOMIC_RELAXED);   /* 홀수: 쓰는 중 */
	__atomic_thread_fence(__ATOMIC_RELEASE);
	memcpy(&p->game, g, sizeof(*g));
	p->frame_no++;
	__atomic_store_n(&p->seq, s + 2, __ATOMIC_RELEASE);   /* 짝수: 다 씀 */
}

const struct view_shm *view_shm_attach(void)
{
	struct view_shm *p;
	int fd = shm_open(VIEW_SHM_NAME, O_RDONLY, 0);

	if (fd < 0)
		return NULL;
	p = mmap(NULL, sizeof(*p), PROT_READ, MAP_SHARED, fd, 0);
	close(fd);
	if (p == MAP_FAILED)
		return NULL;
	if (__atomic_load_n(&p->magic, __ATOMIC_ACQUIRE) != VIEW_SHM_MAGIC ||
	    p->game_size != sizeof(struct game)) {
		munmap(p, sizeof(*p));
		return NULL;
	}
	return p;
}

int view_shm_read(const struct view_shm *p, struct game *out, uint32_t *frame_no)
{
	int tries;

	for (tries = 0; tries < 100; tries++) {
		uint32_t s1 = __atomic_load_n(&p->seq, __ATOMIC_ACQUIRE);
		uint32_t s2, fn;

		if (s1 & 1)
			continue;   /* 게임이 쓰는 중 */
		memcpy(out, (const void *)&p->game, sizeof(*out));
		fn = p->frame_no;
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		s2 = __atomic_load_n(&p->seq, __ATOMIC_RELAXED);
		if (s1 == s2) {
			if (frame_no)
				*frame_no = fn;
			return 1;
		}
	}
	return 0;
}
