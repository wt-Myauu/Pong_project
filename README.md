# Pong_project

임베디드 시스템 기말 프로젝트입니다. 라즈베리 파이 4에 LED 매트릭스, LCD, LED, 부저, 로터리 엔코더를 연결하고, 직접 만든 커널 드라이버와 응용 프로그램으로 퐁 게임을 돌립니다. 게임 화면은 HDMI 모니터에도 함께 보여 줄 수 있습니다.

- **1P 모드**: CPU와 대결합니다. 난이도는 EASY, NORMAL, HARD 세 가지이고, 이기면 클리어 시간이 난이도별 랭킹에 올라갑니다.
- **2P 모드**: 로터리 두 개로 두 사람이 대결합니다.
- 목숨은 각자 5개이고, 먼저 목숨을 모두 잃는 쪽이 집니다.

## 목차

1. [폴더 구성](#폴더-구성)
2. [라즈베리 파이에서 게임 실행하기](#라즈베리-파이에서-게임-실행하기)
3. [HDMI 모니터에 게임 화면 띄우기](#hdmi-모니터에-게임-화면-띄우기)
4. [게임 조작법](#게임-조작법)
5. [문제가 생기면](#문제가-생기면)
6. [더 읽을 문서](#더-읽을-문서)

---

## 폴더 구성

```
Pong_project/
├── include/pong_dev.h   드라이버와 응용 프로그램이 함께 쓰는 약속 (장치 이름, ioctl 번호, 데이터 형식)
├── drivers/             커널 드라이버 5개
│   ├── matrix/          24x16 LED 매트릭스  → /dev/matrix
│   ├── rotary/          로터리 엔코더 2개    → /dev/rotary0, /dev/rotary1
│   ├── lcd/             16x2 문자 LCD       → /dev/lcd
│   ├── led/             목숨 표시 LED 10개   → /dev/led
│   └── buzzer/          부저                → /dev/buzzer
├── app/                 게임 응용 프로그램 (실행 파일 pong)
├── viewer/              HDMI 뷰어 (pong_view)
└── docs/                설계·빌드 문서
```

## 라즈베리 파이에서 게임 실행하기

### 1. 준비물

- 라즈베리 파이 4 (64비트 라즈베리 파이 OS)
- 우분투 VM: 파이용 프로그램을 크로스 컴파일합니다
- VM에 파이 커널 소스를 빌드해 둔 폴더 (수업 실습 때 만든 `linux` 폴더)
- 아래 배선대로 연결한 회로

### 2. 배선 (BCM GPIO 번호)

| 장치 | 연결 |
|---|---|
| LED 매트릭스 (788BS 6개, 74HC595 5개, ULN2803 3개) | DS = GPIO23, SH_CP = GPIO24, ST_CP = GPIO25 |
| 로터리 1P | CLK = GPIO19, DT = GPIO26, SW = GPIO21 |
| 로터리 2P | CLK = GPIO16, DT = GPIO12, SW = GPIO20 |
| LCD (4비트 모드) | RS = GPIO11, E = GPIO5, D4 = GPIO2, D5 = GPIO3, D6 = GPIO6, D7 = GPIO13 |
| LED 1P 목숨 5개 | GPIO4, 17, 27, 22, 10 |
| LED 2P 목숨 5개 | GPIO14, 15, 18, 8, 7 |
| 부저 | GPIO9 → 1kΩ → NPN 트랜지스터(S8050) 베이스 |

매트릭스 회로의 자세한 연결은 [drivers/matrix/matrix.c](drivers/matrix/matrix.c) 맨 위 주석을 참고하세요.

> GPIO9는 SPI와 같이 쓰는 핀이라 파이에서 SPI를 켜면 부저가 동작하지 않습니다 (기본값은 꺼짐).

### 3. VM에서 빌드

크로스 컴파일 환경 변수를 설정합니다. 터미널을 새로 열 때마다 다시 해야 합니다.

```sh
export ARCH=arm64
export CROSS_COMPILE=aarch64-linux-gnu-
```

**드라이버 5개 빌드.** 드라이버 Makefile은 커널 소스가 내 홈 폴더의 `linux` 폴더(`~/linux`)에 있다고 가정합니다.

```sh
cd Pong_project/drivers
for d in matrix rotary lcd led buzzer; do
    make -C $d
done
```

커널 소스가 다른 곳에 있으면 `make -C $d KDIR=/커널/소스/경로`처럼 `KDIR=`로 위치를 알려 줍니다.

각 폴더에 `matrix.ko`, `rotary.ko`, `lcd.ko`, `led.ko`, `buzzer.ko`가 생깁니다.

**게임 빌드**

```sh
cd ../app
make clean && make
```

실행 파일 `pong`이 생깁니다. 정적 링크라서 파이에 라이브러리를 따로 설치하지 않아도 됩니다.

```sh
file pong     # "ARM aarch64"가 나와야 합니다. "x86-64"면 환경 변수 설정을 다시 하세요.
```

### 4. 파이로 복사

프로젝트 최상위 폴더에서 실행합니다. `<사용자>`와 `<파이IP>`는 내 값으로 바꿉니다.

```sh
ssh <사용자>@<파이IP> "mkdir -p ~/pong"
scp drivers/*/*.ko app/pong <사용자>@<파이IP>:~/pong/
```

### 5. 파이에서 드라이버 올리기

```sh
cd ~/pong
sudo insmod matrix.ko
sudo insmod rotary.ko
sudo insmod lcd.ko
sudo insmod led.ko
sudo insmod buzzer.ko
ls /dev/matrix /dev/rotary0 /dev/rotary1 /dev/lcd /dev/led /dev/buzzer
```

장치 파일 6개가 모두 보이면 성공입니다. 장치 파일은 드라이버가 자동으로 만들기 때문에 `mknod`를 하지 않아도 됩니다.

### 6. 게임 실행

```sh
sudo ./pong
```

LCD에 `SELECT PLAYER`가 뜨면 게임이 시작된 것입니다. 조작법은 [게임 조작법](#게임-조작법)을 보세요. Ctrl+C로 끝내면 모든 장치가 꺼집니다.

랭킹은 실행한 폴더의 `ranking.txt`에 저장됩니다. 지우면 랭킹이 초기화됩니다.

**끝난 뒤 드라이버 내리기**

```sh
sudo rmmod matrix rotary lcd led buzzer
```

---

## HDMI 모니터에 게임 화면 띄우기

게임(`pong`)이 공유 메모리 `/dev/shm/pong_view`에 게임 상태를 쓰고, 뷰어(`pong_view`)가 그것을 읽어 모니터에 그립니다. 뷰어는 별도 프로그램이라 꺼지거나 죽어도 게임은 계속됩니다.

파이용 `pong_view`는 raylib과 파이의 그래픽 라이브러리가 필요해서 준비 과정이 깁니다. VM 크로스 컴파일부터 모니터 출력까지의 전체 과정은 **[docs/BUILD.md](docs/BUILD.md)** 에 단계별로 정리되어 있습니다. 순서만 요약하면 아래와 같습니다.

1. 파이에서 raylib을 DRM 방식으로 빌드해 설치
2. 파이의 라이브러리를 VM으로 복사 (`~/pi-sysroot`)
3. VM에서 `cd viewer && make clean && make PLATFORM=DRM SYSROOT=~/pi-sysroot`
4. 파이로 복사한 뒤 터미널 1에서 `sudo ./pong`, 터미널 2에서 `sudo ./pong_view`: 매트릭스와 모니터에 같은 경기가 보이면 성공

모니터는 파이의 **HDMI0 단자(USB-C 전원 단자 바로 옆)** 에 꽂고, 파이는 데스크톱이 아닌 콘솔 모드로 부팅해야 합니다.

---

## 게임 조작법

모든 조작은 로터리 엔코더로 합니다. 노브를 **돌리면** 선택이나 이동, **누르면** 확정입니다.

| 화면 | LCD 표시 (예) | 조작 |
|---|---|---|
| 플레이어 선택 | `SELECT PLAYER` | 1P 노브로 1P/2P 고르고 누름 |
| 난이도 선택 (1P) | `SELECT LEVEL` | 1P 노브로 EASY/NORMAL/HARD 고르고 누름 |
| 카운트다운 | `READY   3` | 약 3초 기다림 (패들은 미리 움직일 수 있음) |
| 경기 | `YOU 5   CPU 5` | 노브를 돌려 패들을 좌우로 움직임 |
| 이니셜 입력 (1P 승리) | `NAME: AB_` | 돌려서 A~Z 고르고 눌러서 한 글자 확정, 3글자 |
| 순위 / 결과 | `ABC  RANK 1` | 약 3초 뒤 처음 화면으로. 누르면 바로 넘어감 |

- 1P는 매트릭스 아래쪽 패들, CPU 또는 2P는 위쪽 패들입니다.
- 공이 패들의 왼쪽 칸에 맞으면 왼쪽 대각선, 가운데 칸은 직진, 오른쪽 칸은 오른쪽 대각선으로 튕깁니다.
- 양쪽의 남은 목숨은 LED 5개씩으로 보입니다.

---

## 문제가 생기면

| 증상 | 원인과 해결 |
|---|---|
| 드라이버 빌드 중 `No such file or directory` (커널 경로) | `KDIR=`에 내 커널 소스 폴더를 정확히 넣으세요 |
| `insmod: ERROR: ... Invalid module format` | 드라이버를 빌드한 커널과 파이에서 돌고 있는 커널 버전이 다릅니다. `uname -r`로 확인하세요 |
| `insmod: ERROR: ... File exists` | 이미 올라가 있습니다. `lsmod`로 확인하고, 다시 올리려면 `sudo rmmod 이름` 후 `insmod` |
| `./pong` 실행 시 `/dev/... : No such file or directory` | 그 장치의 드라이버가 안 올라갔습니다. 게임은 장치 6개가 모두 있어야 시작합니다 |
| `Permission denied` | `sudo`를 붙여 실행하세요 |
| 파이에서 `Exec format error` | x86용으로 빌드되었습니다. `CROSS_COMPILE`을 설정하고 `make clean` 후 다시 빌드하세요 |
| 부저가 안 울림 | 파이에서 SPI가 켜져 있는지 확인하세요 (`/boot/firmware/config.txt`의 `dtparam=spi=on`) |
| `pong_view`에 `GAME NOT RUNNING` | 게임 `pong`이 돌고 있지 않습니다 |

HDMI 관련 문제는 [docs/BUILD.md의 문제 해결 표](docs/BUILD.md#문제가-생기면)를 보세요.

---

## 더 읽을 문서

| 문서 | 내용 |
|---|---|
| [docs/requirements.md](docs/requirements.md) | 요구사항 |
| [docs/app-architecture.md](docs/app-architecture.md) | 게임 프로그램 구조: 스레드 4개, 상태 흐름, CPU AI, 랭킹 |
| [docs/hdmi-viewer.md](docs/hdmi-viewer.md) | HDMI 뷰어 설계 |
| [docs/BUILD.md](docs/BUILD.md) | VM 크로스 컴파일부터 HDMI 출력까지 단계별 가이드 |
| [viewer/README.md](viewer/README.md) | 뷰어 빌드 옵션, 화면 방향 맞추기, 노트북으로 원격 보기 |
