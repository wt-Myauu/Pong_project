/*
 * rank.h — 1P 난이도별 랭킹 (클리어 시간이 짧을수록 위)
 *
 * 파일 한 줄: EASY ABC 2625  (난이도, 이니셜, 프레임 수)
 */
#ifndef RANK_H
#define RANK_H

#include "game.h"

#define RANK_FILE  "ranking.txt"
#define RANK_MAX   10

struct rank_entry {
	char name[4];
	int frames;
};

struct rank_table {
	struct rank_entry e[NUM_LEVELS][RANK_MAX];
	int cnt[NUM_LEVELS];
};

/* 난이도 이름: 랭킹 파일과 LCD 에서 함께 씀 */
extern const char *const LEVEL_NAMES[NUM_LEVELS];

/* 기록 추가. 시간이 같으면 먼저 세운 기록이 위
 * 반환값: 순위 1~RANK_MAX, 순위권 밖이면 0 */
int rank_insert(struct rank_table *t, int level, const char *name, int frames);

/* 파일이 없으면 빈 랭킹으로 시작 */
void rank_load(struct rank_table *t, const char *path);

void rank_save(const struct rank_table *t, const char *path);

#endif /* RANK_H */
