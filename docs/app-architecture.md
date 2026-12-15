# App Architecture Guide

> `app/` 폴더의 퐁 게임 응용 프로그램이 어떻게 나뉘어 있고 어떻게 돌아가는지 정리한 문서이다.
> 1장은 파일마다 맡은 역할, 2장은 프로그램 전체 흐름, 3장은 모듈별 상세 역할과 코드 구성, 4장은 자주 고치는 곳이다.

## 1. 파일별 역할

`.c` 9개, `.h` 4개로 되어 있다.

| 파일 | 역할 | 장치·스레드 코드 |
|---|---|---|
| [game.h](../app/game.h) | 게임 상수, CPU 난이도 구조체, 게임 상태 구조체 `struct game`, `logic_tick`·CPU 판단·화면 내용 함수 선언 | 없음 |
| [game.c](../app/game.c) | 게임 규칙(서브, 패들 충돌, 실점, 상태 전환)과 1P 모드의 CPU 상대(1단계, 난이도 표) | 없음 |
| [ai.c](../app/ai.c) | CPU 판단 2단계(노려 치기)와 3단계(시뮬레이션) | 없음 |
| [rank.h](../app/rank.h) / [rank.c](../app/rank.c) | 난이도별 랭킹: 정렬, 파일 읽기·쓰기 | 없음 |
| [view.c](../app/view.c) | 게임 상태를 매트릭스 비트맵, LCD 글자, LED 비트로 바꾸기 | 없음 |
| [shared.h](../app/shared.h) | 스레드끼리 함께 쓰는 데이터, 장치 fd 묶음, 스레드 함수 선언 | 있음 |
| [input.c](../app/input.c) | 입력 스레드: 로터리 2개 읽기 | 있음 |
| [output.c](../app/output.c) | 출력 스레드: 매트릭스, LCD, LED, 부저에 쓰기 | 있음 |
| [ai_thread.c](../app/ai_thread.c) | AI 스레드: HARD의 3단계 시뮬레이션을 다른 코어에서 계산 | 있음 |
| [view_shm.h](../app/view_shm.h) / [view_shm.c](../app/view_shm.c) | HDMI 뷰어용 공유 메모리: 게임 상태를 매 프레임 `/dev/shm/pong_view`에 복사 | 있음 |
| [main.c](../app/main.c) | 시작점: 장치 열기·닫기, 공유 메모리 만들기, 스레드 생성, 로직 루프 | 있음 |
| [Makefile](../app/Makefile) | 빌드 (`make` 하면 실행 파일 `pong`) | |

### 1.1 나눈 기준

**장치를 건드리는 코드와 건드리지 않는 코드를 나눴다.**

- **위쪽 4개 모듈** (game, ai, rank, view): `open`, `read`, `write`, `ioctl`, `pthread`를 쓰지 않는다. 라즈베리 파이 없이 PC에서도 컴파일하고 테스트할 수 있다.
- **아래쪽 5개 모듈** (input, output, ai_thread, view_shm, main): 장치, 스레드, 공유 메모리를 다룬다. 게임 규칙은 모른 채 위 모듈의 함수를 부르거나 `struct game`을 복사하기만 한다.

파일 안에서만 쓰는 함수는 모두 `static`으로 숨겼다. 그래서 헤더에는 다른 파일이 실제로 부르는 함수만 남아 있다.

### 1.2 include 관계

```
main.c ───► shared.h, rank.h, view_shm.h
input.c ──► shared.h
output.c ─► shared.h
ai_thread.c ► shared.h
view_shm.c ► view_shm.h
view.c ───► game.h, rank.h
game.c ───► game.h, rank.h
ai.c ─────► game.h
rank.c ───► rank.h

shared.h ─► game.h
view_shm.h ► game.h     (struct game 을 그대로 공유 메모리에 넣음)
rank.h ───► game.h      (NUM_LEVELS 상수)
game.h ───► pong_dev.h  (MATRIX_COLS, MATRIX_ROWS)
```

game.h는 어떤 헤더도 거꾸로 include하지 않는다. `struct rank_table`이 필요한 자리에는 `struct rank_table;`처럼 이름만 미리 선언해 둬서, 헤더끼리 서로 include하는 순환이 없다.

---

## 2. 전체 흐름

### 2.1 프로그램 시작부터 끝까지

```
main()
 ├─ open_devices()       로터리 2, 매트릭스, LED, LCD, 부저 열기 (하나라도 실패하면 종료)
 ├─ signal(SIGINT)       Ctrl+C 를 누르면 running = 0
 ├─ srand(time)          서브 방향, CPU 실수 확률용
 ├─ rank_load()          ranking.txt 읽기 (없으면 빈 랭킹)
 ├─ state = ST_MODE      플레이어 선택 화면부터
 ├─ view_shm_create()    HDMI 뷰어용 공유 메모리 (실패하면 경고만, 게임은 계속)
 ├─ 입력 스레드, 출력 스레드, AI 스레드 생성
 │
 ├─ while (running)      ← main 이 로직 스레드가 됨, 약 16ms 마다
 │    ├─ 잠금
 │    ├─ logic_tick()    입력을 반영해 게임 한 프레임 진행
 │    ├─ 입력 버퍼 비우기, need_save 확인
 │    ├─ cpu_ask 가 늘었으면 게임 상태를 ai_req 에 복사하고 AI 스레드 깨우기
 │    ├─ 게임 상태를 snap 에 복사
 │    ├─ 잠금 해제
 │    ├─ view_shm_publish(snap)          ← 뷰어를 기다리지 않음
 │    └─ need_save 였으면 rank_save()   ← 파일 쓰기는 잠금 밖에서
 │
 ├─ AI 스레드 깨우기 (pthread_cond_broadcast), 세 스레드가 끝나기를 기다림 (pthread_join)
 └─ close_devices()
```

### 2.2 스레드 4개와 데이터 흐름

| 스레드 | 파일 | 주기 | 하는 일 |
|---|---|---|---|
| 입력 | input.c | 약 1ms | 로터리 2개를 읽어 `in_delta`, `in_press`에 더함 |
| 로직 | main.c (main) | 약 16ms | 입력을 가져가 `logic_tick`으로 게임 상태를 바꿈 |
| 출력 | output.c | 약 16ms | 게임 상태를 복사해 매트릭스, LCD, LED, 부저에 씀 |
| AI | ai_thread.c | 요청이 올 때 | HARD에서 공이 CPU 쪽으로 출발할 때마다 `ai_search`로 받을 칸을 계산해 `cpu_target`을 바꿈 |

```
 /dev/rotary0,1                                          /dev/matrix, lcd, led, buzzer
      │                                                              ▲
      ▼                                                              │
 [입력 스레드] ──더하기──► in_delta / in_press                  [출력 스레드]
                              │                                     ▲
                              ▼ 가져가며 비움                        │ 복사(snap)
                        [로직 스레드] ──logic_tick──► struct game ───┘
                              │                           │
                              ▼ need_save 일 때           ▼ 매 프레임 복사 (view_shm_publish)
                         ranking.txt               /dev/shm/pong_view ──► HDMI 뷰어 (별도 프로세스)
```

HDMI 뷰어(`viewer/pong_view`)는 다른 프로세스라서 스레드 표에 없다. 자세한 흐름은 [hdmi-viewer.md](hdmi-viewer.md)에 있다.

AI 스레드는 로직 스레드와 조건 변수(`ai_cond`)로 주고받는다.

```
[로직 스레드] ── cpu_ask 증가 ──► ai_req 복사 + signal ──► [AI 스레드]
      ▲                                                     │ 잠금 밖에서 ai_search
      └──────── game.cpu_target 덮어쓰기 (같은 공일 때만) ◄──┘
```

네 스레드가 함께 쓰는 것은 모두 `struct shared` 하나에 들어 있고, 잠금(`lock`) 하나로 보호한다.

**잠금 규칙**: 잠금 안에서는 복사와 갱신만 한다. 장치 I/O와 파일 쓰기는 잠금을 푼 뒤에 한다. 그래야 LCD처럼 느린 장치에 쓰는 동안 다른 스레드가 기다리지 않는다.

### 2.3 게임 상태 흐름

`struct game`의 `state` 값에 따라 `logic_tick`의 `switch`가 갈린다.

```mermaid
stateDiagram-v2
    direction LR
    ST_MODE: ST_MODE (플레이어 선택)
    ST_LEVEL: ST_LEVEL (난이도 선택)
    ST_COUNTDOWN: ST_COUNTDOWN (3·2·1)
    ST_PLAYING: ST_PLAYING (경기)
    ST_NAME: ST_NAME (이니셜 입력)
    ST_RANK: ST_RANK (순위 표시)
    ST_RESULT: ST_RESULT (결과 표시)

    ST_MODE --> ST_LEVEL: 1P
    ST_MODE --> ST_COUNTDOWN: 2P
    ST_LEVEL --> ST_COUNTDOWN
    ST_COUNTDOWN --> ST_PLAYING
    ST_PLAYING --> ST_NAME: 1P 승리
    ST_PLAYING --> ST_RESULT: 1P 패배 / 2P 종료
    ST_NAME --> ST_RANK
    ST_RANK --> ST_MODE: 약 3초 또는 버튼
    ST_RESULT --> ST_MODE: 약 3초 또는 버튼
```

| 상태 | 입력 | 넘어가는 조건 | LCD 화면 (예) |
|---|---|---|---|
| ST_MODE | 1P 로터리로 1P/2P 고르기 | 버튼 | `SELECT PLAYER` / `>1P       2P` |
| ST_LEVEL | 1P 로터리로 EASY/NORMAL/HARD 고르기 | 버튼 | `SELECT LEVEL` / `< EASY >` |
| ST_COUNTDOWN | 패들 움직이기 가능 | 180프레임(약 3초) 지남 | `READY   3` / `VS CPU EASY` |
| ST_PLAYING | 패들 움직이기 | 한쪽 목숨 0 | `YOU 5   CPU 5` / `TIME 00:12.3` |
| ST_NAME | 로터리로 A~Z, 버튼으로 한 글자 확정 | 3글자 확정 | `CLEAR 00:42.1` / `NAME: AB_` |
| ST_RANK | 버튼으로 건너뛰기 | 180프레임 또는 버튼 | `EASY 00:42.1` / `ABC  RANK 1` |
| ST_RESULT | 버튼으로 건너뛰기 | 180프레임 또는 버튼 | `CPU WIN` 또는 `1P WIN!` / `TIME ...` |

### 2.4 경기장 좌표

```
          x = 0 ──────────── 24칸 ──────────── x = 23
 y = 0   ┌─────────███ ← CPU / 2P 패들 (TOP_Y) ───┐
         │                                        │
  16칸   ▏ 왼쪽 벽           ●             오른쪽 벽 ▕
         │                                        │
 y = 15  └─────────███ ← 1P 패들 (BOTTOM_Y) ──────┘
```

- 패들은 위(y = 0)와 아래(y = 15) 줄에 가로로 놓이고, 길이 3칸으로 좌우로 움직인다. `paddle[p]`는 패들 맨 왼쪽 칸의 x다.
- 공은 `dy`(+1 아래, -1 위)로 위아래를 오가고, `dx`(-1, 0, +1)는 좌우 기울기다. 왼쪽·오른쪽 벽에 닿으면 `dx`가 뒤집힌다.
- 배열 번호: `[0]`은 아래쪽 1P, `[1]`은 위쪽 CPU 또는 2P다. `paddle`, `lives`, `winner`, 입력 `delta`/`press` 모두 같은 규칙이다.

### 2.5 경기 중 한 프레임 (ST_PLAYING)

1. 경기 시간 `frames`를 1 늘린다.
2. 1P 패들을 로터리 회전량만큼 움직인다. 2P 모드면 2P 패들도 움직인다.
3. 실점 뒤 멈춤(`pause`) 중이면 남은 프레임을 줄이고, 0이 되면 점수를 딴 쪽이 실점한 쪽으로 서브한다. 이번 프레임은 여기서 끝난다.
4. 1P 모드면 CPU 패들을 `cpu_target` 쪽으로 움직인다 (`cpu_update`).
5. 6프레임(`BALL_TICKS`)마다 공을 한 칸 움직인다 (`ball_move`).
   - 패들 바로 앞 줄(y = 1 또는 14)에 왔으면 `paddle_check`로 맞았는지 판정한다.
   - 맞으면: 맞은 칸에 따라 좌우 기울기를 정하고(왼쪽 칸 → 왼쪽 45°, 가운데 → 직진, 오른쪽 칸 → 오른쪽 45°) 위아래 방향을 뒤집는다. 짧게 삑. 1P가 받아쳤으면 CPU가 받을 칸을 정한다 (`cpu_new_ball`).
   - 놓치면: 공을 패들 줄까지 보여 주고 목숨 -1. 길게 삐-. 목숨이 0이면 경기 끝, 아니면 30프레임 멈춘다.

---

## 3. 모듈별 상세 역할과 코드 구성

### 3.1 game.h — 상수, 게임 상태, 공개 함수

**상수** (속도, 시간, 크기를 조정할 때는 여기만 고친다)

| 상수 | 값 | 뜻 |
|---|---|---|
| `FRAME_MS` | 16 | 로직·출력 한 프레임 (ms) |
| `BALL_TICKS` | 6 | 공은 6프레임마다 한 칸 |
| `COUNTDOWN_FRAMES` | 180 | 카운트다운 약 3초 |
| `MSG_FRAMES` | 180 | 결과·순위 화면 약 3초 |
| `PADDLE_LEN` | 3 | 패들 길이 |
| `LIVES_MAX` | 5 | 목숨 |
| `TOP_Y` / `BOTTOM_Y` | 0 / 15 | CPU·2P 패들 줄 / 1P 패들 줄 |
| `NUM_LEVELS` | 3 | 난이도 수 |

**`struct game`** — 게임 한 판에 필요한 모든 값. 로직 스레드만 바꾸고, 출력 스레드는 복사본을 읽는다.

| 묶음 | 필드 |
|---|---|
| 화면 상태 | `state`, `mode`, `level`, `menu` |
| 공 | `ball_x`, `ball_y`, `dx`, `dy` |
| 선수 | `paddle[2]`, `lives[2]`, `winner` |
| 시간 | `frames`(경기 시간), `countdown`, `msg`(결과 화면 남은 프레임), `tick`(공 이동 주기), `pause`(실점 뒤 멈춤), `serve_dy` |
| 효과음 | `beep`(부저를 켤 남은 프레임) |
| CPU | `cpu_err`(이번 공에서 빗나갈 칸 수), `cpu_tick`, `cpu_target`(패들 가운데가 갈 x), `cpu_ask`(3단계 계산 요청 번호) |
| 랭킹 | `name[4]`, `name_pos`, `rank`, `need_save` |

**공개 함수**

| 함수 | 정의된 곳 | 부르는 곳 |
|---|---|---|
| `logic_tick` | game.c | main.c |
| `step_x` | game.c | game.c, ai.c (같은 반사 규칙) |
| `ai_aim` | ai.c | game.c (NORMAL, HARD의 첫 목표) |
| `ai_search` | ai.c | ai_thread.c (HARD) |
| `build_bitmap`, `build_lcd`, `build_led` | view.c | output.c |

### 3.2 game.c — 게임 규칙과 CPU

밖에서 부르는 입구는 `logic_tick`과 `step_x`(ai.c도 같은 반사 규칙을 씀)이고, 나머지는 모두 `static`이다. 파일은 위에서부터 네 부분으로 되어 있다.

**① CPU 난이도 표** (파일 맨 위, 구조체 선언은 game.h)

```c
struct cpu_level { int react_y, move_ticks, miss_pct, think, sims; };
const struct cpu_level CPU_LEVELS[NUM_LEVELS] = { ... };
```

| 값 | 뜻 | EASY | NORMAL | HARD |
|---|---|---|---|---|
| `react_y` | 위로 오는 공이 이 y까지 올라오면 따라가기 시작 | 9 | 10 | 11 |
| `move_ticks` | CPU 패들이 몇 프레임마다 한 칸 움직이는지 | 9 | 8 | 7 |
| `miss_pct` | 일부러 빗나갈 확률(%) | 20 | 10 | 5 |
| `think` | 판단 방식 (아래 표) | 1 | 2 | 3 |
| `sims` | 3단계: 후보 하나당 시뮬레이션 횟수 | 0 | 0 | 2000 |

CPU가 움직일 수 있는 칸 수는 약 `react_y × BALL_TICKS ÷ move_ticks`이다(EASY 6칸, NORMAL 7.5칸, HARD 9.4칸). 가운데에서 끝까지는 약 11칸이라서, 사람이 패들 끝 칸으로 꺾어 치면 CPU가 못 따라갈 수 있다. 값은 시작값이고, 실제로 경기해 보며 조정한다.

| `think` | 이름 | CPU가 받을 칸을 고르는 방법 | 계산하는 곳 |
|---|---|---|---|
| 1 | 단순 계산 | 공이 올 x에 패들 가운데를 맞춤 (직진으로 되돌림) | `predict_x` (game.c) |
| 2 | 노려 치기 | 칸 3개 중 제시간에 닿는 것마다 공이 사람 줄 어디에 떨어질지 계산하고, 사람 패들에서 가장 먼 칸을 고름 | `ai_aim` (ai.c) |
| 3 | 시뮬레이션 | 닿는 칸마다 앞으로의 랠리를 `sims`번 시뮬레이션해(사람의 반응 지연·속도·오차·노리는 칸은 무작위로 가정) 승점이 가장 높은 칸을 고름 | `ai_search` (ai.c), AI 스레드 |

**② 공과 패들**

| 함수 | 하는 일 |
|---|---|
| `wrap(v, n)` | 음수도 0 ~ n-1로 돌려 주는 나머지. 메뉴와 글자 선택이 끝에서 처음으로 넘어가게 함 |
| `move_paddle(s, p, delta)` | 패들을 delta 칸 움직이고 0 ~ 21 안으로 자름 |
| `step_x(x, dx)` | 공을 좌우로 한 칸. 벽 밖으로 나가면 `dx`를 뒤집어 반사. CPU 예측도 같은 함수를 써서 예측과 실제 궤적이 어긋나지 않음 |

**③ CPU 상대**

| 함수 | 하는 일 |
|---|---|
| `predict_x(s)` | 공이 위 줄(y = 0)에 닿을 때의 x를 `step_x`로 미리 계산 |
| `cpu_new_ball(s)` | 공이 CPU 쪽으로 출발할 때마다 `miss_pct`% 확률로 `cpu_err`를 ±2로 정하고, `think`에 따라 `cpu_target`을 정함. 3단계는 먼저 `ai_aim`으로 정해 두고 `cpu_ask`를 늘려 AI 스레드에 계산을 요청 |
| `cpu_update(s)` | 공이 위로 오고 `react_y` 줄까지 올라왔으면(`ball_y <= react_y`) 목표 = `cpu_target` + `cpu_err`, 아니면 가운데로 돌아감. `move_ticks` 프레임마다 목표 쪽으로 한 칸 |

**④ 경기 진행**

| 함수 | 하는 일 |
|---|---|
| `serve(s, dy)` | 서브하는 쪽 패들 가운데 바로 앞에서 dy 방향으로 출발 (첫 서브는 랜덤으로 한쪽, 이후엔 점수를 딴 쪽). CPU 쪽으로 가면 `cpu_new_ball` |
| `bounce(s, cell)` | 맞은 칸으로 방향 결정: 왼쪽 칸 → 왼쪽 45°, 가운데 → 직진, 오른쪽 칸 → 오른쪽 45° |
| `match_end(s)` | 1P가 이기면 `ST_NAME`, 아니면 `ST_RESULT` |
| `paddle_check(s, p)` | 맞음·놓침 판정. 다음 칸이나 지금 칸이 패들 3칸 안이면 맞은 것 (모서리에 스친 공도 인정) |
| `ball_move(s)` | 패들 바로 앞 줄이면 `paddle_check`, 아니면 한 칸 이동 |
| `match_start(s, mode)` | 패들 가운데, 목숨 5, 공 가운데, 시간 0, 카운트다운 시작 |
| `logic_tick(s, rk, delta, press)` | **공개.** 한 프레임 진행. 맨 앞에서 `beep`을 1 줄이고 `switch (state)`로 상태별 처리 (2.3, 2.5 참고) |

부저 길이는 `beep`에 프레임 수로 넣는다: 타격 3, 실점 15, 카운트다운 숫자마다 5. 부저를 실제로 켜고 끄는 건 출력 스레드다 (3.7).

### 3.2.1 ai.c — CPU 판단 2·3단계

| 함수 | 하는 일 |
|---|---|
| `land_x` (static) | 공을 정한 줄까지 `step_x`로 따라간 x |
| `make_plan` (static) | 받을 칸 후보(가운데 칸 먼저) 중 `react_y`·`move_ticks` 제한으로 제시간에 닿는 것만 모음. 없으면 가장 가까운 후보 |
| `ai_aim` | 2단계. 후보마다 받아친 공이 사람 줄에 닿을 x를 구해 사람 패들 가운데에서 가장 먼 후보 |
| `hit_cell`, `move_to`, `rally` (static) | 3단계 시뮬레이션 한 판. 사람 차례(무작위 사람 모델) → CPU 차례(1단계 + 난이도 제한)를 2번까지 진행. 사람이 놓치면 2점, CPU가 놓치면 0점, 승부가 안 나면 1점 |
| `ai_search` | 3단계. 후보마다 `rally`를 `sims`번 돌려 점수 합이 가장 큰 후보 |

`hit_cell`은 game.c `paddle_check`와 같은 판정 규칙이다. 한쪽을 바꾸면 다른 쪽도 같이 바꿔야 시뮬레이션이 실제 경기와 맞는다.

### 3.2.2 ai_thread.c — AI 스레드

1. `ai_cond`에서 기다리다가 `ai_seq`가 바뀌면 `ai_req`를 복사하고 잠금을 푼다.
2. 잠금 밖에서 `ai_search`를 돌리고 걸린 시간을 잰다(`ai_us`). 계산하는 동안에도 다른 스레드는 멈추지 않는다.
3. 다시 잠그고, 그 공이 아직 날아오는 중(`game.cpu_ask == 요청 번호`, 경기 중)일 때만 `cpu_target`을 덮어쓴다.

난수는 `rand_r(&seed)`로 스레드마다 따로 쓴다.

### 3.3 rank.h / rank.c — 랭킹

1P가 CPU를 이기면 클리어 시간(프레임 수)으로 난이도별 상위 10개를 남긴다. **시간이 짧을수록 위**다.

```c
struct rank_entry { char name[4]; int frames; };
struct rank_table {
	struct rank_entry e[NUM_LEVELS][RANK_MAX];   /* 난이도별 10개 */
	int cnt[NUM_LEVELS];                         /* 난이도별 들어 있는 개수 */
};
```

| 함수 | 하는 일 |
|---|---|
| `rank_insert(t, level, name, frames)` | 들어갈 자리를 찾아 뒤를 한 칸씩 밀고 넣음. 시간이 같으면 먼저 세운 기록이 위. 순위(1~10)를 돌려주고, 순위권 밖이면 0 |
| `rank_load(t, path)` | 파일을 한 줄씩 읽어 `rank_insert`. 파일이 없으면 빈 랭킹 |
| `rank_save(t, path)` | 난이도별로 전부 파일에 씀 |
| `LEVEL_NAMES[]` | `"EASY"`, `"NORMAL"`, `"HARD"`. 파일과 LCD에서 함께 씀 |

파일 형식은 한 줄에 `난이도 이니셜 프레임수`이다 (예: `EASY ABC 2625`). 파일 이름은 `RANK_FILE`(`ranking.txt`)이고, 실행한 폴더에 생긴다.

### 3.4 view.c — 화면 내용 만들기

게임 상태(`const struct game *`)를 받아 버퍼만 채운다. 장치에 쓰는 건 output.c가 한다. 선언은 game.h에 있다.

| 함수 | 결과 |
|---|---|
| `build_bitmap(s, bmp)` | 48바이트 매트릭스 비트맵. 카운트다운과 경기 중에만 패들 2개와 공을 켬. 비트 순서는 pong_dev.h 약속대로 |
| `build_lcd(s, buf)` | 33바이트 (1행 16 + 2행 16 + `'\0'`). 상태별 글자는 2.3의 표 참고 |
| `build_led(s)` | 10비트. 경기 중에만 켬. bit 0~4 = 1P 목숨, bit 5~9 = CPU 또는 2P 목숨 |
| `format_time` (static) | 프레임 수를 `MM:SS.s`로 (프레임 × 16ms) |
| `set_dot` (static) | 비트맵의 (x, y) 칸 하나 켜기 |

### 3.5 shared.h — 스레드 공유 데이터

```c
struct devices {
	int rot[2];                    /* [0] 1P, [1] 2P 로터리 */
	int matrix, led, lcd, buzzer;
};

struct shared {
	pthread_mutex_t lock;
	struct game game;      /* 로직이 바꾸고 출력이 복사해 감 */
	int in_delta[2];       /* 입력 스레드가 쌓고 로직이 가져가며 비움 */
	int in_press[2];
	struct devices dev;    /* 열고 닫기는 main, 읽기·쓰기는 각 스레드 */

	pthread_cond_t ai_cond;   /* 3단계 요청이 오면 AI 스레드를 깨움 */
	struct game ai_req;       /* 요청할 때의 게임 상태 복사본 */
	int ai_seq;               /* 마지막으로 보낸 요청 번호 (game.cpu_ask) */
	long ai_us;               /* 마지막 계산에 걸린 시간 (µs) */
};

extern volatile sig_atomic_t running;   /* 0 이 되면 모든 스레드가 끝남 */

void *input_thread(void *arg);    /* arg = struct shared * */
void *output_thread(void *arg);
void *ai_thread(void *arg);
```

main.c에 `static struct shared sh` 하나만 있고, 스레드를 만들 때 `&sh`를 인자로 넘긴다. 그래서 전역 변수는 `running` 하나뿐이다.

### 3.6 input.c — 입력 스레드

약 1ms마다 `/dev/rotary0`, `/dev/rotary1`을 `read`해서 `struct rotary_data { delta, pressed }`를 받는다. 드라이버는 읽을 때마다 쌓인 값을 0으로 비우므로 같은 회전을 두 번 세지 않는다.

값이 있을 때만 잠금을 잡고 `in_delta`, `in_press`에 **더한다**. 로직 스레드가 16ms마다 가져가며 비우므로, 그 사이 여러 번 돌린 양이 합쳐져 하나도 빠지지 않는다.

### 3.7 output.c — 출력 스레드

약 16ms마다:

1. 잠금 안에서 `sh->game`을 `snap`에 복사만 하고 바로 푼다.
2. view.c 함수로 비트맵, LCD 글자, LED 비트를 만든다.
3. 장치에 쓴다.
   - **매트릭스**: 매 프레임 씀
   - **LCD**: 글자가 바뀌었을 때만 씀 (LCD는 느리다)
   - **LED**: 값이 바뀌었을 때만 씀
   - **부저**: `beep > 0` 여부가 바뀌었을 때만 `BUZZER_ON` / `BUZZER_OFF`

`running`이 0이 되면 매트릭스, LED, LCD, 부저를 모두 끄고 끝난다.

| 함수 | 하는 일 |
|---|---|
| `output_thread(arg)` | 위 루프 |
| `dev_write` (static) | `write` 결과를 무시하는 래퍼. 화면은 다음 프레임에 다시 쓰므로 한 번 실패해도 괜찮음 |

### 3.8 main.c — 시작점과 로직 스레드

흐름은 2.1과 같다.

| 함수 | 하는 일 |
|---|---|
| `main` | 초기화, 스레드 생성, 로직 루프, 종료 |
| `open_devices` (static) | 장치 6개를 표 순서대로 연다. 먼저 모두 -1로 채워 두고, 실패하면 그 장치 경로를 `perror`로 알려 주고 -1을 돌려줌 |
| `close_devices` (static) | -1이 아닌 것만 닫음. 여는 도중 실패했어도 안전 |
| `on_sigint` (static) | Ctrl+C를 누르면 `running = 0` |

신경 쓴 점:

- `logic_tick`, 입력 버퍼 비우기, `need_save` 확인을 **한 번의 잠금 안에서** 한다. 그래서 입력이 프레임 사이에 사라지지 않는다.
- `rank_save`(파일 쓰기)는 잠금을 푼 뒤에 한다. 랭킹 표 `ranks`는 로직 스레드만 쓰므로 잠금 밖에서 읽어도 안전하다.
- 3단계 요청(`cpu_ask`가 늘었는지 확인하고 `ai_req`에 복사)도 같은 잠금 안에서 한다. 계산은 AI 스레드가 잠금 밖에서 하므로 로직 프레임이 밀리지 않는다.
- HDMI 뷰어용 복사는 잠금 안에서 `snap`에 복사만 하고, 공유 메모리에 쓰는 `view_shm_publish`는 잠금을 푼 뒤에 한다. 공유 메모리를 못 만들었으면(`view == NULL`) 경고만 띄우고 게임은 그대로 진행한다.
- `running`이 0이 되면 루프가 모두 빠져나온다. 조건 변수에서 잠든 AI 스레드는 `pthread_cond_broadcast`로 깨운 뒤, 스레드가 끝나기를 기다리고 장치를 닫는다.

### 3.9 view_shm.h / view_shm.c — HDMI 뷰어용 공유 메모리

게임 상태를 다른 프로세스인 HDMI 뷰어(`viewer/pong_view`)에 넘긴다. 게임은 쓰기만 하고 뷰어를 기다리지 않는다.

```c
struct view_shm {
	uint32_t magic;       /* 'PONG' */
	uint32_t game_size;   /* sizeof(struct game): 게임과 뷰어가 같은 game.h 로 빌드됐는지 확인 */
	uint32_t seq;         /* seqlock 번호 (홀수 = 쓰는 중) */
	uint32_t frame_no;    /* 게임이 쓴 프레임 수: 멈춰 있으면 게임이 꺼진 것 */
	struct game game;
};
```

| 함수 | 쓰는 쪽 | 하는 일 |
|---|---|---|
| `view_shm_create()` | 게임 | `/dev/shm/pong_view`를 만들고 `flock`으로 잠금. 쓰는 프로그램이 이미 있으면 `NULL` (`errno = EBUSY`) |
| `view_shm_publish(p, g)` | 게임 | seq를 홀수로 → `struct game` 복사, `frame_no` + 1 → seq를 짝수로. `p`가 `NULL`이면 아무것도 안 함 |
| `view_shm_attach()` | 뷰어 | 읽기 전용으로 붙음. magic이나 `game_size`가 다르면 `NULL` |
| `view_shm_read(p, out, frame_no)` | 뷰어 | seq가 짝수이고 복사 전후로 같을 때만 성공 (최대 100번 다시 시도) |

`struct game`을 바꾸면 크기가 달라지므로 게임과 뷰어를 둘 다 다시 빌드해야 한다. 공유 메모리 이름은 환경 변수 `PONG_VIEW_SHM=/다른이름`으로 바꿀 수 있다(테스트용).

### 3.10 Makefile

```
make          # 실행 파일 pong
make clean    # pong 삭제
sudo ./pong   # 드라이버 모듈(insmod)을 먼저 올려 둘 것
```

- 오브젝트(`.o`)를 따로 만들지 않고 `SRCS` 전체를 한 번에 컴파일한다. 소스나 헤더(`HDRS`)가 하나라도 바뀌면 전부 다시 빌드한다.
- `CC = $(CROSS_COMPILE)gcc`: VM에서 `export CROSS_COMPILE=aarch64-linux-gnu-`를 해 두면 파이용으로 크로스 컴파일한다.
- `-static`: PC와 파이의 glibc 버전이 달라도 파이에서 실행되도록 정적 링크한다.
- `LDLIBS = -pthread -lrt`: 스레드와 공유 메모리(`shm_open`)용이다.

---

## 4. 자주 고치는 곳

| 하고 싶은 것 | 고칠 곳 |
|---|---|
| 공 속도 | game.h `BALL_TICKS` (작을수록 빠름) |
| 목숨 수, 패들 길이 | game.h `LIVES_MAX`, `PADDLE_LEN` (목숨은 LED가 5개씩이라 5 이하) |
| 카운트다운·결과 화면 시간 | game.h `COUNTDOWN_FRAMES`, `MSG_FRAMES` |
| 1P와 CPU 위치 바꾸기 | game.h `TOP_Y`, `BOTTOM_Y` |
| 난이도별 CPU 세기 | game.c 맨 위 `CPU_LEVELS[]` (반응·속도·실수 확률, 판단 단계 `think`, 3단계 시뮬레이션 횟수 `sims`) |
| 3단계 사람 모델, 내다보는 깊이 | ai.c `rally`의 무작위 범위, `RALLY_TURNS` |
| 효과음 길이 | game.c에서 `beep =` 하는 곳 (타격, 실점, 카운트다운) |
| LCD 문구 | view.c `build_lcd` |
| 랭킹 개수, 파일 이름 | rank.h `RANK_MAX`, `RANK_FILE` |
| `struct game` 필드 추가·변경 | game.h. HDMI 뷰어도 같은 game.h로 다시 빌드해야 함 (크기가 다르면 뷰어가 `WAITING FOR GAME`에 멈춤) |
