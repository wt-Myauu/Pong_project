/*
 * rank.c — 1P 랭킹 파일 읽기/쓰기 (담당: 이유찬)
 * 파일 형식 (한 줄에 하나): ABC 42 5
 */
#include <stdio.h>
#include <string.h>
#include "rank.h"

RankEntry g_rank[RANK_MAX];
int       g_rank_count;

void rank_load(void)
{
	g_rank_count = 0;
	/* TODO: RANK_FILE 을 열어 한 줄씩 읽기. 실패하면 그냥 빈 랭킹 (N-06) */
}

int rank_insert(const char *name, int score, int level)
{
	(void)name; (void)score; (void)level;
	/* TODO: 들어갈 자리를 찾아 뒤를 한 칸씩 밀고 삽입.
	 *       동점이면 기존 기록 뒤에 넣는다 (먼저 세운 기록이 위, F-16) */
	return 0;
}

void rank_save(void)
{
	/* TODO: RANK_FILE 에 g_rank 를 한 줄씩 쓰기 */
}
