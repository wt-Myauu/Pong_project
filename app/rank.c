/*
 * rank.c — 랭킹 정렬과 파일 읽기/쓰기
 */
#include <stdio.h>
#include <string.h>
#include "rank.h"

const char *const LEVEL_NAMES[NUM_LEVELS] = { "EASY", "NORMAL", "HARD" };

int rank_insert(struct rank_table *t, int level, const char *name, int frames)
{
	struct rank_entry *r = t->e[level];
	int n = t->cnt[level];
	int i = n;

	/* 들어갈 자리 i 찾기: 맨 뒤에서부터 나보다 느린 기록을 지나 앞으로 감
	 * 시간이 같으면 먼저 세운 기록이 위 */
	while (i > 0 && r[i - 1].frames > frames)
		i--;
	if (i >= RANK_MAX)
		return 0;   /* 순위권 밖 */
	if (n == RANK_MAX)
		n--;        /* 표가 꽉 찼으면 꼴찌 기록은 밀려나 없어짐 */
	/* i 번부터 뒤의 기록을 한 칸씩 뒤로 밀어 자리를 비움 */
	memmove(&r[i + 1], &r[i], (n - i) * sizeof(r[0]));
	strncpy(r[i].name, name, 3);
	r[i].name[3] = '\0';
	r[i].frames = frames;
	t->cnt[level] = n + 1;
	return i + 1;
}

void rank_load(struct rank_table *t, const char *path)
{
	FILE *fp = fopen(path, "r");
	char lv[8], name[4];
	int frames, i;

	if (!fp)
		return;   /* 파일이 없으면 빈 랭킹 */
	while (fscanf(fp, "%7s %3s %d", lv, name, &frames) == 3)
		for (i = 0; i < NUM_LEVELS; i++)
			if (strcmp(lv, LEVEL_NAMES[i]) == 0)
				rank_insert(t, i, name, frames);
	fclose(fp);
}

void rank_save(const struct rank_table *t, const char *path)
{
	FILE *fp = fopen(path, "w");
	int i, j;

	if (!fp)
		return;
	for (i = 0; i < NUM_LEVELS; i++)
		for (j = 0; j < t->cnt[i]; j++)
			fprintf(fp, "%s %s %d\n", LEVEL_NAMES[i], t->e[i][j].name, t->e[i][j].frames);
	fclose(fp);
}
