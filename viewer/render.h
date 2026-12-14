/*
 * render.h — 게임 상태를 1920x1080 화면에 그리기
 *
 * 모든 좌표는 가상 화면 1920x1080 기준이다.
 * 실제 창 크기가 달라도 pong_view.c 가 비율에 맞게 늘이거나 줄인다.
 *
 * 화면 방향
 *   게임 로직의 격자는 가로 24 x 세로 16 이지만, 실제 매트릭스는 세로로 2x3
 *   (가로 16 x 세로 24) 으로 세워 둘 수 있다. 모니터도 실제 매트릭스와 같은 방향으로
 *   보이도록, 매트릭스 테스트(test_matrix corner)에서 본 모양을 그대로 지정한다.
 *
 *   방향 코드 = "<(0,0) 이 보이는 모서리>-<3칸 막대 방향>"
 *     모서리: TL 왼쪽 위, TR 오른쪽 위, BL 왼쪽 아래, BR 오른쪽 아래
 *     막대:   h 가로로 3칸, v 세로로 3칸
 *   예) TR-v : (0,0) 이 오른쪽 위에 보이고, 3칸 막대가 아래로 뻗음
 *       TL-h : 코드 그대로 (가로 24 x 세로 16)
 */
#ifndef RENDER_H
#define RENDER_H

#include "game.h"
#include "interp.h"

#define VIEW_W  1920
#define VIEW_H  1080

#define ORIENT_DEFAULT "TR-v"

/* 방향 코드를 지정. 잘못된 코드면 0 을 반환하고 기존 방향을 유지 */
int render_set_orient(const char *code);

/* connected = 0 이면 게임이 꺼져 있다는 안내를 함께 그림 */
void render_frame(const struct game *g, const struct interp *ip, double now, int connected);

/* 게임 상태를 한 번도 받지 못했을 때 */
void render_waiting(double now);

#endif /* RENDER_H */
