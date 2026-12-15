# HDMI 뷰어 동작 흐름

> 게임 상태를 HDMI 모니터(1920x1080)에 그리는 `viewer/` 의 동작을 흐름도로 정리한 문서이다.
> 1장은 전체 구조, 2장은 게임 쪽, 3장은 뷰어 쪽, 4장은 공유 메모리 동기화, 5장은 보간, 6장은 개발용 전달 프로그램, 7장은 실행 방법과 문제 해결이다.
> 실행 명령과 빌드 방법은 [viewer/README.md](../viewer/README.md) 에 더 자세히 있다.

## 1. 전체 구조

게임(`app/pong`)과 뷰어(`viewer/pong_view`)는 **서로 다른 프로세스**다.
둘은 공유 메모리 `/dev/shm/pong_view` 하나로만 연결된다.

```mermaid
flowchart LR
    subgraph PI["라즈베리 파이 한 대"]
        direction LR
        ROT["/dev/rotary0, 1"] --> GAME
        subgraph GAME["app/pong (게임 프로세스)"]
            IN["입력 스레드"] --> LOGIC["로직 스레드 (main)<br/>logic_tick 16ms"]
            LOGIC --> OUT["출력 스레드"]
            LOGIC <--> AI["AI 스레드<br/>(HARD 시뮬레이션)"]
        end
        OUT --> DEV["/dev/matrix, lcd, led, buzzer"]
        LOGIC -- "view_shm_publish<br/>(매 프레임 복사)" --> SHM[("/dev/shm/pong_view<br/>공유 메모리")]
        SHM -- "view_shm_read<br/>(60fps)" --> VIEW["viewer/pong_view<br/>(뷰어 프로세스)"]
        VIEW --> HDMI["HDMI 모니터"]
    end
```

| 구성 | 하는 일 | 파일 |
|---|---|---|
| 게임 프로세스 | 규칙 계산, 매트릭스·LCD·LED·부저 출력, 매 프레임 상태를 공유 메모리에 복사 | `app/main.c` 외 |
| 공유 메모리 | 게임 상태(`struct game`) 한 벌과 동기화 번호 | `app/view_shm.c/.h` |
| 뷰어 프로세스 | 공유 메모리를 읽어 보간하고 그림 | `viewer/pong_view.c`, `interp.c`, `render.c` |

### 왜 스레드가 아니라 별도 프로세스인가

- 뷰어가 죽거나 HDMI 가 없어 그래픽 초기화에 실패해도 **게임은 그대로 돈다.**
  (같은 프로세스의 스레드였다면 함께 죽는다. raylib 5.5 의 `InitWindow` 는 초기화에 실패해도 계속 진행하다가 죽을 수 있다.)
- 게임은 공유 메모리에 쓰기만 하고 **뷰어를 기다리지 않는다.** 그래서 렌더링이 게임 타이밍에 영향을 주지 않는다.
- 뷰어는 아무 때나 켜고 끌 수 있다.

---

## 2. 게임 쪽 흐름 (app/main.c)

기존 로직 루프에 공유 메모리 복사만 더했다. 잠금 규칙(잠금 안에서는 복사만, I/O 는 잠금 밖)을 그대로 따른다.

```mermaid
flowchart TD
    A["시작: open_devices, rank_load"] --> B["view_shm_create()"]
    B -- 성공 --> C["view = 공유 메모리"]
    B -- "실패 (다른 프로그램이 이미 씀 등)" --> C2["view = NULL<br/>경고만 출력, 게임은 계속"]
    C --> L
    C2 --> L
    L["while (running)"] --> M["잠금"]
    M --> N["logic_tick()"]
    N --> N2["입력 버퍼 비우기, need_save 확인<br/>HARD 면 AI 스레드에 요청"]
    N2 --> O["snap = sh.game (복사)"]
    O --> P["잠금 해제"]
    P --> Q["view_shm_publish(view, &snap)<br/>view 가 NULL 이면 아무것도 안 함"]
    Q --> R["need_save 면 rank_save()"]
    R --> S["usleep(16ms)"]
    S --> L
```

---

## 3. 뷰어 쪽 흐름 (viewer/pong_view.c)

뷰어는 60fps 로 아래를 반복한다. 게임 상태를 **읽을 수 있느냐**와 **게임이 살아 있느냐**에 따라 화면이 셋으로 나뉜다.

```mermaid
flowchart TD
    S["시작: 방향 설정(--orient), 창 열기<br/>기본 전체 화면, F11 로 전환"] --> F["매 프레임"]
    F --> A{"공유 메모리에<br/>붙어 있나?"}
    A -- 아니오 --> T{"마지막 시도 후<br/>1초 지났나?"}
    T -- 예 --> AT["view_shm_attach()<br/>파일 있음 + magic 'PONG'<br/>+ struct game 크기 같음"]
    T -- 아니오 --> W
    AT -- 실패 --> W
    AT -- 성공 --> R
    A -- 예 --> R{"view_shm_read()<br/>성공?"}
    R -- 예 --> U["frame_no 가 바뀌었으면<br/>last_change = 지금"]
    U --> I["interp_update()<br/>보간 위치 갱신"]
    I --> H
    R -- 아니오 --> H{"한 번이라도<br/>읽은 적 있나?"}
    H -- 아니오 --> W["WAITING FOR GAME..."]
    H -- 예 --> L{"최근 1초 안에<br/>frame_no 가 바뀌었나?"}
    L -- 예 --> G["게임 화면 그리기<br/>(경기장 / 메뉴 / 결과)"]
    L -- 아니오 --> D["마지막 화면 + GAME NOT RUNNING"]
    W --> E["화면 출력 (EndDrawing)"]
    G --> E
    D --> E
    E --> F
```

| 화면 | 뜻 |
|---|---|
| `WAITING FOR GAME...` | 게임이 한 번도 안 켜졌거나, 게임과 뷰어가 다른 `game.h` 로 빌드됨 |
| 게임 화면 | 정상 |
| `GAME NOT RUNNING` | 게임이 돌다가 꺼짐 (마지막 화면을 어둡게 보여 줌) |

### 화면 그리기 (viewer/render.c)

```mermaid
flowchart LR
    G["struct game"] --> ST{"state"}
    ST -- "ST_COUNTDOWN, ST_PLAYING" --> M["경기 화면<br/>경기장(꺼진 LED 칸) → 패들 → 공 → 양옆 정보<br/>카운트다운이면 큰 숫자"]
    ST -- "ST_MODE, ST_LEVEL" --> MN["메뉴 화면"]
    ST -- "ST_NAME, ST_RANK" --> NR["이니셜 입력 / 순위"]
    ST -- "ST_RESULT" --> RS["승자 표시"]
```

- 모든 좌표는 가상 화면 1920x1080 기준이고, 실제 창 크기에 맞춰 `Camera2D` 로 늘이거나 줄인다.
- 실제 매트릭스는 세로 2x3 이라서, 로직의 24x16 격자를 돌려서 그린다.
  방향은 `test_matrix corner` 로 확인해 `--orient` 로 지정한다 (기본 `TR-v`).

---

## 4. 공유 메모리 동기화 (seqlock)

잠금(mutex) 없이 읽고 쓴다. 게임 쪽은 절대 기다리지 않고, 읽는 쪽이 필요하면 다시 읽는다.

```mermaid
sequenceDiagram
    participant G as 게임 (쓰기)
    participant M as 공유 메모리
    participant V as 뷰어 (읽기)
    G->>M: seq = 홀수 (쓰는 중)
    G->>M: struct game 복사, frame_no + 1
    G->>M: seq = 짝수 (다 씀)
    V->>M: seq 읽기 (s1)
    Note over V: s1 이 홀수면 처음부터 다시
    V->>M: struct game 복사
    V->>M: seq 다시 읽기 (s2)
    Note over V: s1 == s2 면 성공<br/>다르면 복사 도중 바뀐 것 → 다시 (최대 100번)
```

**쓰는 프로그램은 한 컴퓨터에 하나만**: `view_shm_create()` 가 파일에 잠금(`flock`)을 건다.
`pong`, `pong_mock`, `pong_bridge recv` 중 둘째로 켠 것은 `Device or resource busy` 로 실패한다.
(잠금이 없으면 두 게임이 번갈아 써서 화면이 프레임마다 바뀌는 문제가 생긴다.)

---

## 5. 보간 흐름 (viewer/interp.c)

판정은 게임 로직의 격자 하나뿐이고, 뷰어는 칸 사이를 부드럽게 이어서 그리기만 한다.
공은 6프레임(약 96ms)마다 한 칸 움직이므로, 칸이 바뀔 때마다 96ms 동안 새 칸으로 이동시킨다.

```mermaid
flowchart TD
    A["새 스냅숏"] --> B{"공의 격자 위치가<br/>바뀌었나?"}
    B -- 아니오 --> P
    B -- 예 --> C{"한 칸보다 크게 바뀌었나?<br/>또는 상태가 바뀌었나?"}
    C -- "예 (서브, 경기 시작)" --> SN["바로 그 칸으로 (보간 안 함)"]
    C -- 아니오 --> D{"위아래 방향(dy)이 바뀌었고<br/>목숨은 그대로인가?"}
    D -- "예 (패들에 맞음)" --> BM["지금 위치 → 패들 면 → 새 칸<br/>두 구간으로 96ms"]
    D -- 아니오 --> LN["지금 위치 → 새 칸<br/>직선으로 96ms"]
    SN --> P["패들: 목표 칸을 지수적으로 따라감<br/>4칸 넘게 차이 나면 바로"]
    BM --> P
    LN --> P
```

- 화면은 매트릭스보다 **최대 약 0.1초 늦게** 같은 경로를 따라간다. 앞질러 가지는 않는다.
- 목숨이 줄면 `ev_miss`, 패들에 맞으면 `ev_hit` 가 켜진다 (효과용, 4단계에서 사용).

---

## 6. 개발용: 파이 게임을 노트북에서 보기 (viewer/bridge.c)

공유 메모리는 한 컴퓨터 안에서만 보인다. 개발할 때 파이의 진짜 게임을 노트북 화면으로 보려면 `pong_bridge` 로 와이파이(UDP)를 거쳐 옮긴다. **발표 때는 쓰지 않는다** (발표에서는 뷰어를 파이에서 직접 실행).

```mermaid
flowchart LR
    subgraph PI["라즈베리 파이"]
        PG["app/pong"] --> PS[("/dev/shm/pong_view")]
        PS --> SEND["pong_bridge send 노트북IP<br/>새 프레임마다 UDP 전송"]
    end
    subgraph LAP["노트북"]
        RECV["pong_bridge recv<br/>크기·magic 확인 후 복사"] --> LS[("/dev/shm/pong_view")]
        LS --> LV["pong_view"]
    end
    SEND -- "UDP 5555 (약 60번/초)" --> RECV
```

노트북에서는 `pong_bridge recv` 가 게임 대신 공유 메모리에 쓰는 프로그램이 된다. 그래서 노트북의 `pong_mock` 과 동시에 켤 수 없다.

---

## 7. 실행 방법 요약과 문제 해결

| 하고 싶은 것 | 실행 |
|---|---|
| 노트북에서 화면 개발 | `./pong_mock &` → `./pong_view` |
| 파이에서 발표용 실행 | `sudo ./pong` (app) → `./pong_view` (viewer) |
| 파이 게임을 노트북에서 보기 | 노트북 `./pong_bridge recv &` → `./pong_view`, 파이 `./pong_bridge send 노트북IP` |

| 증상 | 원인 | 해결 |
|---|---|---|
| 계속 `WAITING FOR GAME` | 게임이 안 켜짐, 또는 게임과 뷰어가 다른 `game.h` 로 빌드됨 | 게임 실행 확인, `make clean && make` |
| 화면이 프레임마다 다른 게임으로 바뀜 | 쓰는 프로그램이 둘 이상 (예전 버전) | `pkill pong_mock` 후 하나만 실행 (지금 버전은 잠금으로 막음) |
| `Device or resource busy` | 다른 게임·`pong_mock`·`pong_bridge recv` 가 이미 켜져 있음 | `pgrep -a pong` 으로 찾아서 끔 |
| `GAME NOT RUNNING` | 게임이 꺼짐 | 게임 다시 실행 |
| 노트북에서 브리지 화면이 안 나옴 | 다른 와이파이, 방화벽, IP 틀림 | 같은 와이파이 확인, `sudo ufw allow 5555/udp`, `hostname -I` |
