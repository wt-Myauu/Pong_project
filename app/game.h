/*
 * game.h — 퐁 게임 규칙 (담당: 이유찬)
 *
 * game.c 는 장치를 건드리지 않는다 (open / read / write / /dev 없음).
 * 그래서 파이 없이 PC 에서도 컴파일·테스트할 수 있다.
 */
#ifndef GAME_H
#define GAME_H

#include "state.h"

/* 새 경기 준비 (공 위치, 목숨, 점수 초기화) */
void game_reset(GameState *s, GameMode mode);

/* 한 프레임(약 16ms) 진행: 공 이동, 충돌, 점수, 목숨, 레벨
 * 반환값: 경기가 끝났으면 1, 아니면 0 */
int game_step(GameState *s);

/* 로터리 회전량만큼 패들 이동 (경기장 밖으로 나가지 않게) */
void game_move_paddle(GameState *s, int player, int delta);

#endif /* GAME_H */
