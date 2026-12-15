# HDMI 뷰어 (pong_view)

게임 상태를 1920x1080 HDMI 화면에 그리는 별도 프로그램이다.
매트릭스·LCD·LED 는 지금처럼 게임(`app/pong`)이 그리고, 모니터는 이 뷰어가 그린다.

## 처음 보는 사람을 위한 설명

### 한 문장으로

> 게임이 칠판에 "지금 공은 여기, 패들은 여기"라고 계속 적어 두면,
> 뷰어는 그 칠판을 1초에 60번 들여다보고 모니터에 예쁘게 그린다.

- **게임(`app/pong`)**: 공을 움직이고, 패들에 맞았는지·점수를 잃었는지 판정한다. 규칙은 전부 여기 있다.
- **뷰어(`viewer/pong_view`)**: 게임이 적어 둔 내용을 **그리기만** 한다. 규칙을 바꾸거나 판정하지 않는다.
- 둘은 서로 다른 프로그램이라, 뷰어를 끄거나 뷰어가 고장 나도 게임은 멈추지 않는다.

### 용어 풀이

| 용어 | 쉬운 뜻 |
|---|---|
| 공유 메모리 | 두 프로그램이 같이 보는 칠판. 파일 위치는 `/dev/shm/pong_view` |
| 프레임 | 한 장면. 게임은 16ms(0.016초)마다 한 장면씩 진행한다 |
| fps | 1초에 그리는 장면 수. 뷰어는 60fps (1초에 60번) |
| 격자 / 칸 | 게임 판은 가로 24칸 x 세로 16칸짜리 바둑판. 공과 패들은 칸 위에만 있다 |
| 보간(interp) | 칸에서 칸으로 "뚝뚝" 움직이는 공을, 칸 사이를 채워 "스르륵" 움직이게 보이는 것 |
| seqlock | 칠판에 적는 중인지 표시하는 번호. 적는 도중의 반쯤 쓴 내용을 읽지 않게 해 준다 (자세한 건 `app/view_shm.h`) |
| raylib | 화면에 사각형·원·글자를 그려 주는 무료 그림 라이브러리 |
| DRM 빌드 | 데스크톱 화면 없이 HDMI 모니터에 바로 그리는 방식 (파이를 콘솔로 부팅했을 때) |
| 가상 도화지 | 항상 1920x1080 크기라고 생각하고 그린 뒤, 실제 모니터 크기에 맞춰 늘이거나 줄인다 |

### 코드 읽는 순서

1. **`pong_view.c`**: 시작점. 매 프레임 "칠판 읽기 → 위치 계산 → 그리기"를 반복하는 큰 흐름만 보면 된다.
2. **`interp.h` → `interp.c`**: 공을 부드럽게 움직이는 방법. 파일 맨 위 설명부터 읽는다.
3. **`render.h` → `render.c`**: 무엇을 어디에 그리는지. 맨 아래 `render_frame()`부터 거꾸로 따라 올라가면 쉽다.
4. **`mock.c`**: 파이 없이 노트북에서 개발할 때 쓰는 가짜 게임.
5. **`bridge.c`**, **`hello_hdmi.c`**: 개발·점검용 도구. 발표 때는 쓰지 않는다.

각 파일 맨 위에 `[한 줄 요약]`, `[왜 필요한가]`, `[하는 일]` 같은 설명을 달아 두었다.

## 구조

```
app/pong (게임)                          viewer/pong_view (뷰어)
  로직 스레드 16ms 마다                     60fps 마다
  logic_tick → 잠금 안에서 복사(snap)        공유 메모리 읽기 (seqlock, 잠금 없음)
  잠금 밖에서 view_shm_publish(snap) ──►   /dev/shm/pong_view ──► interp(보간) ──► render(그리기)
```

| 파일 | 역할 |
|---|---|
| `app/view_shm.h/.c` | 공유 메모리 만들기·붙기, seqlock 쓰기·읽기 (게임과 뷰어가 함께 씀) |
| `viewer/pong_view.c` | 뷰어 시작점: 창 열기, 매 프레임 읽고 그리기, 게임 꺼짐 감지 |
| `viewer/interp.c/.h` | 격자 좌표를 칸 사이에서 부드럽게 (공, 패들) |
| `viewer/render.c/.h` | 경기장·패들·공·정보 패널·메뉴 화면 그리기 |
| `viewer/mock.c` | 파이 없이 개발용: 진짜 `game.c` 규칙 + 자동 입력으로 공유 메모리에 씀 |
| `viewer/hello_hdmi.c` | 1단계: raylib 이 HDMI 에 그릴 수 있는지만 확인 |

### 왜 스레드가 아니라 별도 프로세스인가

- raylib 5.5 의 `InitWindow` 는 HDMI 가 없어 초기화에 실패해도 그대로 진행하다가 죽을 수 있다.
  같은 프로세스의 스레드였다면 **게임까지 함께 죽는다.** 별도 프로세스면 뷰어만 죽는다.
- 게임은 공유 메모리에 쓰기만 하고 뷰어를 기다리지 않는다 (seqlock 이라 잠금이 없음).
- 뷰어를 끄거나, 게임 중간에 켜도 된다. 게임이 꺼지면 뷰어에 `GAME NOT RUNNING` 이 뜬다.

### 보간 (매트릭스와 어긋나지 않나?)

- 판정은 `game.c` 의 24x16 격자 하나뿐이다. 뷰어는 그 칸을 따라가며 그리기만 한다.
- 공은 6프레임(약 96ms)마다 한 칸 움직인다. 칸이 바뀌면 "지금 그리던 위치 → 새 칸"을 96ms 동안 이동시킨다.
  그래서 화면은 매트릭스보다 **최대 약 0.1초 늦게** 같은 경로를 따라간다 (앞질러 가는 일은 없음).
- 패들에 맞으면 패들 면을 찍고 돌아오도록 중간점을 넣는다 (직선 보간이면 패들 앞에서 꺾여 보임).
- 서브·경기 시작처럼 공이 한 칸보다 크게 움직이면 보간하지 않고 바로 옮긴다.

## 화면 방향 맞추기 (세로 2x3 매트릭스)

게임 로직은 가로 24 x 세로 16 격자지만, 실제 매트릭스는 세로로 2x3 (가로 16 x 세로 24) 으로 세워 둔다.
모니터도 실제 매트릭스와 같은 방향으로 보여야 하므로, 매트릭스 테스트에서 본 모양을 뷰어에 알려 준다.

```sh
cd drivers/matrix/test/matrix && make && sudo ./test_matrix corner
```

매트릭스에 (0,0) 칸과, 거기서 뻗은 3칸 막대·2칸 막대가 보인다. 이걸 보고 방향 코드를 고른다.

| (0,0) 이 보이는 곳 | 3칸 막대가 세로로 | 3칸 막대가 가로로 |
|---|---|---|
| 왼쪽 위 | `TL-v` | `TL-h` |
| 오른쪽 위 | `TR-v` (기본값) | `TR-h` |
| 왼쪽 아래 | `BL-v` | `BL-h` |
| 오른쪽 아래 | `BR-v` | `BR-h` |

```sh
./pong_view --orient BL-v
```

세로 2x3 이면 3칸 막대는 세로로 보이므로 `-v` 중 하나다. 맞는 코드를 찾으면 `render.h` 의 `ORIENT_DEFAULT` 를 바꿔 둔다.
방향이 맞으면 매트릭스와 모니터에서 1P 패들이 같은 쪽에 보이고, 공도 같은 쪽으로 움직인다.

## 1단계: 라즈베리 파이에서 raylib 확인 (가장 먼저)

### 1-1. 데스크톱이 켜져 있는지 확인

```sh
systemctl get-default
# graphical.target  → 데스크톱 부팅: 아래 "데스크톱 빌드"
# multi-user.target → 콘솔 부팅:     아래 "DRM 빌드" (권장, 전체 화면이 가장 확실)
```

모니터는 **HDMI0 (USB-C 전원 단자 바로 옆 microHDMI)** 에 꽂는다.

### 1-2. raylib 설치 (둘 중 하나만)

**DRM 빌드 (콘솔 부팅)**
```sh
sudo apt install -y build-essential git libdrm-dev libegl1-mesa-dev libgles2-mesa-dev libgbm-dev
git clone --depth 1 -b 5.5 https://github.com/raysan5/raylib.git
cd raylib/src
make PLATFORM=PLATFORM_DRM
sudo make install            # /usr/local/lib/libraylib.a, /usr/local/include/raylib.h
```

**데스크톱 빌드 (데스크톱 부팅)**
```sh
sudo apt install -y build-essential git libx11-dev libxrandr-dev libxi-dev libxcursor-dev \
                    libxinerama-dev libgl1-mesa-dev mesa-utils
glxinfo -B | grep "OpenGL version"     # 파이 4 는 보통 2.1 또는 3.1 로 나옴
git clone --depth 1 -b 5.5 https://github.com/raysan5/raylib.git
cd raylib/src
make PLATFORM=PLATFORM_DESKTOP GRAPHICS=GRAPHICS_API_OPENGL_21   # 파이 4 는 OpenGL 3.3 을 지원하지 않음
sudo make install
```

### 1-3. hello_hdmi 실행

```sh
cd viewer
make hello_hdmi              # 데스크톱 빌드
make hello_hdmi PLATFORM=DRM # DRM 빌드
./hello_hdmi
```

**성공 기준**: 모니터에 하늘색 사각형이 좌우로 움직이고, 10초 뒤 터미널에
`해상도 1920 x 1080, 평균 60.0 FPS` 비슷하게 찍힌다.

**자주 나는 문제**
- DRM 빌드인데 `DISPLAY: Failed to ...`: 데스크톱이 켜져 있으면 화면을 잡을 수 없다.
  `sudo systemctl stop lightdm` 후 다시 실행하거나 데스크톱 빌드를 쓴다.
- 권한 오류: `groups` 에 `video`, `render` 가 있는지 확인. 없으면 `sudo ./hello_hdmi` 로 한 번 확인.
- 데스크톱 빌드에서 창이 안 뜸: SSH 로 실행했다면 `DISPLAY=:0 ./hello_hdmi`.

## 2~3단계: 뷰어 실행

```sh
cd viewer
make                         # 또는 make PLATFORM=DRM
./pong_mock &                # 가짜 게임 (1P EASY). ./pong_mock 2p, ./pong_mock 1p 2 도 가능
./pong_view                  # 전체 화면으로 열림 (F11: 창 ↔ 전체 화면, ESC: 끝내기)
./pong_view --window         # 1280x720 창으로 열기 (터미널과 같이 볼 때)
```

노트북(리눅스·맥)에서도 raylib 만 설치하면 똑같이 `make` → `./pong_mock &` → `./pong_view` 로 개발할 수 있다.

### 진짜 게임과 함께

```sh
cd app && make && sudo ./pong      # 터미널 1
cd viewer && ./pong_view           # 터미널 2 (SSH 로 실행해도 됨)
```

게임을 `sudo` 로 실행하면 공유 메모리 파일이 root 소유가 되지만 읽기 권한(0644)이 있어 뷰어는 일반 사용자로 실행해도 된다.

### VM 에서 파이용으로 크로스 컴파일

파이에서 직접 빌드하지 않고, VM 에서 app 처럼 `CROSS_COMPILE` 을 export 해 두고 빌드해 파이에 복사한다.

```sh
export CROSS_COMPILE=aarch64-linux-gnu-
cd viewer
make clean
make pong_mock pong_bridge                    # raylib 이 필요 없어 바로 됨 (정적 링크)
make PLATFORM=DRM SYSROOT=~/pi-sysroot        # hello_hdmi, pong_view 까지 전부
scp pong_view pong_mock pong_bridge 사용자@파이IP:~/
```

- `pong_view`, `hello_hdmi` 는 GL·EGL 정적 라이브러리가 없어서 정적 링크가 안 된다.
  그래서 파이의 라이브러리를 복사해 둔 폴더(SYSROOT)에 맞춰 링크한다.
- SYSROOT 만들기: 파이에 1-2 의 **DRM 빌드**로 raylib 을 설치한 뒤, 파이의 `/usr/include`, `/usr/lib`, `/usr/local` 을 VM 의 `~/pi-sysroot/usr/` 아래로 복사한다.
  ```sh
  mkdir -p ~/pi-sysroot/usr
  rsync -a 사용자@파이IP:/usr/include 사용자@파이IP:/usr/lib 사용자@파이IP:/usr/local ~/pi-sysroot/usr/
  ```
- 오브젝트(.o)를 따로 만들지 않고 소스에서 바로 빌드하므로, 노트북용과 파이용을 번갈아 빌드할 때는 그 사이에 `make clean` 을 한다
  (안 하면 이미 있는 파일을 최신으로 보고 다시 빌드하지 않는다).

### 파이의 진짜 게임을 노트북에서 보기 (개발용)

`pong_bridge` 가 파이의 게임 상태를 와이파이(UDP)로 노트북에 보내 준다. 발표 때는 쓰지 않는다.
파이에 raylib 을 설치하지 않아도 된다. 파이용 프로그램은 노트북에서 크로스 컴파일해 복사한다.

```sh
# 노트북: 파이용 빌드 (크로스 컴파일)
export CROSS_COMPILE=aarch64-linux-gnu-
cd app && make clean && make                       # 파이용 게임 (공유 메모리 포함)
cd ../viewer && make clean && make pong_bridge     # 파이용 pong_bridge
scp ../app/pong pong_bridge 사용자@파이IP:~/        # 드라이버 .ko 도 평소처럼 복사

# 노트북: 노트북용 뷰어·브리지 다시 빌드
unset CROSS_COMPILE
make clean && make

# 노트북: 받을 준비 (먼저)
pkill pong_mock              # 노트북에서 가짜 게임이 돌고 있으면 끔
hostname -I                  # 노트북 IP 확인 (예: 192.168.0.23)
./pong_bridge recv &
./pong_view --window

# 파이 (SSH): 드라이버를 평소처럼 insmod 한 뒤
sudo ./pong                              # 터미널 1: 진짜 게임
./pong_bridge send 192.168.0.23          # 터미널 2: 노트북 IP
```

- 노트북 방화벽이 켜져 있으면 `sudo ufw allow 5555/udp`
- 파이와 노트북은 같은 와이파이에 있어야 한다.
- 공유 메모리에 쓰는 프로그램(`pong`, `pong_mock`, `pong_bridge recv`)은 한 컴퓨터에서 하나만 켤 수 있다.
  둘째 것은 `Device or resource busy` 를 띄우고 끝난다 (게임 `pong` 은 경고만 띄우고 게임은 계속).

### 확인할 것 (완료 기준)

- [ ] 모니터 60fps 근처 (`hello_hdmi` 결과)
- [ ] 뷰어를 켜고 꺼도 매트릭스 화면과 게임 속도가 그대로
- [ ] HDMI 를 뽑거나 `pkill pong_view` 해도 게임은 계속
- [ ] 게임을 끄면 뷰어에 `GAME NOT RUNNING`
- [ ] 매트릭스와 모니터의 공이 같은 경로로 움직임 (모니터가 최대 약 0.1초 늦음)

`./pong_view --shot a.png 5` 는 5초 뒤 화면을 저장하고 끝낸다 (파일은 pong_view 와 같은 폴더에 생김).
