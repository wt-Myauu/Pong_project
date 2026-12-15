/*
 * render.h — 게임 상태를 모니터 화면(1920x1080)에 그리기
 *
 * [좌표 기준]
 *   모든 그림은 "가로 1920, 세로 1080 픽셀짜리 가상 도화지" 기준으로 그린다.
 *   실제 모니터나 창 크기가 달라도 pong_view.c 가 이 도화지를 통째로 늘이거나 줄여서 맞춘다.
 *   그래서 여기서는 모니터 크기를 신경 쓰지 않아도 된다.
 *
 * [화면 방향]
 *   게임 속 판은 가로 24칸 x 세로 16칸이다. 그런데 실제 LED 매트릭스는
 *   세로로 세워서(가로 16칸 x 세로 24칸) 놓을 수도 있다.
 *   모니터도 실제 매트릭스와 "같은 방향"으로 보여야 헷갈리지 않으므로,
 *   매트릭스 테스트(test_matrix corner)에서 눈으로 본 모양을 방향 코드로 알려 준다.
 *
 *   방향 코드 = "<(0,0) 칸이 보이는 모서리>-<3칸 막대가 뻗은 방향>"
 *     모서리: TL 왼쪽 위, TR 오른쪽 위, BL 왼쪽 아래, BR 오른쪽 아래
 *     막대:   h 가로로 3칸, v 세로로 3칸
 *   예) TR-v : (0,0) 이 오른쪽 위에 보이고, 3칸 막대가 아래로 뻗음
 *       TL-h : 게임 코드 속 모양 그대로 (가로 24 x 세로 16)
 */
#ifndef RENDER_H
#define RENDER_H

#include "game.h"
#include "interp.h"

/* 가상 도화지 크기 (픽셀) */
#define VIEW_W  1920
#define VIEW_H  1080

/* 아무것도 지정하지 않았을 때 쓰는 방향 (세로로 세운 2x3 매트릭스) */
#define ORIENT_DEFAULT "TR-v"

/* 방향 코드를 정한다. 코드가 잘못됐으면 0 을 돌려주고 원래 방향을 그대로 둔다 */
int render_set_orient(const char *code);

/* 한 장면을 그린다 (경기 화면 또는 메뉴 화면).
 * connected = 0 이면 "게임이 꺼져 있음" 안내를 위에 덮어 그린다 */
void render_frame(const struct game *g, const struct interp *ip, double now, int connected);

/* 게임 상태를 아직 한 번도 받지 못했을 때 보여 주는 대기 화면 */
void render_waiting(double now);

#endif /* RENDER_H */
