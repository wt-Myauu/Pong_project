# web — 관전 페이지

휴대폰 브라우저로 경기를 실시간으로 보는 페이지입니다 (요구사항 F-18, F-20).
외부 라이브러리 없이 `index.html` 파일 하나로 동작합니다.

## 바로 보기 (목업 모드)

파이가 없어도 **가짜 데이터(목업)**로 화면을 볼 수 있습니다.

1. `index.html`을 더블클릭해 브라우저로 엽니다.
2. 파일로 열면(`file://`) 자동으로 목업 모드가 켜지고, 오른쪽 위에 `MOCK`이 표시됩니다.

## 목업 화면 바꾸는 법

주소창의 파일 경로 뒤에 `?mock=...`을 붙이고 새로고침합니다.

| 주소 끝에 붙이는 것 | 보이는 화면 |
| --- | --- |
| (없음) 또는 `?mock` | 1P 한 판 → 2P 한 판을 번갈아 반복 |
| `?mock=1p` | 1P만 반복 (카운트다운 → 경기 → 게임 오버) |
| `?mock=2p` | 2P만 반복 (카운트다운 → 경기 → 승자 표시) |

예시:
```
file:///D:/.../Pong_project/web/index.html?mock=2p
```

파이에서 서버를 켠 상태라도 `http://<파이 주소>:8080/?mock=2p`처럼 붙이면 서버 데이터 대신 목업으로 볼 수 있습니다.

### 메뉴·이름 입력·랭킹 화면 보기

목업은 카운트다운, 경기 진행, 게임 오버, 승자 표시만 자동으로 돌립니다.
다른 상태 화면을 확인하려면 `index.html` 아래쪽 `mockState()` 함수의 `return` 바로 위에 한 줄을 넣어 상태를 고정합니다.

```js
// 예: 이름 입력 화면 고정
return { mode: '1P', state: 'NAME', name: 'AB_' };

// 예: 메뉴 화면 고정
return { mode: '1P', state: 'MENU' };

// 예: 랭킹 2위 화면 고정
return { mode: '1P', state: 'RANK', rank: 2, score: 21, level: 3, lives: [0, 0] };
```

확인이 끝나면 그 줄을 지웁니다.

### 목업 동작 조정

`mockState()` 안의 값을 바꾸면 됩니다.

| 바꿀 것 | 위치 | 설명 |
| --- | --- | --- |
| 공을 받아칠 확률 | `Math.random() < 0.85` | 낮추면 목숨이 빨리 줄어 게임이 빨리 끝남 |
| 화면 갱신 속도 | `setTimeout(tick, MOCK ? 100 : POLL_MS)`의 `100` | 목업 모드의 갱신 주기(ms). 커지면 공이 느려짐 |
| 카운트다운 속도 | `m.t % 10` | 숫자 하나가 바뀌는 데 걸리는 틱 수 |
| 결과 화면 유지 시간 | `m.t > 30` | 게임 오버·승자 화면이 떠 있는 틱 수 |

## 실제 서버와 연결

목업이 아닐 때는 500ms마다 `GET /state`를 요청합니다.
C 서버는 아래 형식의 JSON을 응답하면 됩니다 (`index.html` 맨 위 주석과 같음).

```json
{
  "mode": "1P",
  "state": "PLAYING",
  "score": 21,
  "level": 3,
  "lives": [4, 5],
  "ball": [12, 7],
  "paddle": [6, 9],
  "paddle_len": 3,
  "countdown": 3,
  "name": "AB_",
  "rank": 2,
  "winner": 1
}
```

| 필드 | 설명 |
| --- | --- |
| `mode` | `"1P"` 또는 `"2P"` |
| `state` | `MENU`, `NAME`, `COUNTDOWN`, `PLAYING`, `GAMEOVER`, `RANK`, `WINNER` |
| `score`, `level` | 1P 레벨 가중 점수와 레벨 |
| `lives` | `[1P, 2P]` 남은 목숨 (0~5) |
| `ball` | `[x, y]` (x 0~23, y 0~15) |
| `paddle` | `[왼쪽 패들 위쪽 y, 오른쪽 패들 위쪽 y]` |
| `countdown` | 카운트다운 숫자 (`COUNTDOWN`일 때) |
| `name` | 입력 중인 이니셜 (`NAME`일 때) |
| `rank` | 순위, 0이면 순위권 밖 (`RANK`일 때) |
| `winner` | 승자 1 또는 2 (`WINNER`일 때) |

## C 서버에 넣기

빌드할 때 HTML을 C 배열로 바꿔 서버에 넣습니다.

```bash
xxd -i web/index.html > src/index_html.h
```
