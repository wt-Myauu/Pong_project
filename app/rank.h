/*
 * rank.h — 1P 랭킹 (담당: 이유찬)  요구사항 F-15, F-16, N-06
 */
#ifndef RANK_H
#define RANK_H

#define RANK_MAX  10
#define RANK_FILE "ranking.txt"

typedef struct {
	char name[4];   /* 이니셜 3글자 */
	int  score;
	int  level;
} RankEntry;

extern RankEntry g_rank[RANK_MAX];
extern int       g_rank_count;

/* 파일에서 읽기. 파일이 없거나 깨져 있으면 빈 랭킹으로 시작 (N-06) */
void rank_load(void);

/* 기록 추가 후 정렬. 동점이면 먼저 세운 기록이 위 (F-16)
 * 반환값: 순위 1~10, 순위권 밖이면 0 */
int rank_insert(const char *name, int score, int level);

/* 파일에 저장 */
void rank_save(void);

#endif /* RANK_H */
