# HDMI 렌더링 테스트 가이드 (VM 우분투 → 라즈베리 파이 4)

이 문서를 따라 하면 **VM 우분투에서 프로그램을 빌드하고, 라즈베리 파이로 옮겨서, HDMI 모니터에 게임 화면이 나오는 것**까지 확인할 수 있습니다.

## 전체 흐름

```
[VM 우분투]                                [라즈베리 파이 4]
 소스 코드 ──(크로스 컴파일)──> 실행 파일 ──(scp 복사)──> 실행 ──> HDMI 모니터에 화면
                  ▲
       파이의 라이브러리 복사본(sysroot)
```

- **크로스 컴파일**: PC(x86)에서 파이(ARM, aarch64)용 실행 파일을 만드는 것입니다. 파이에서 직접 빌드하면 느리기 때문에 PC에서 합니다.
- **sysroot**: 파이의 헤더와 라이브러리를 PC에 복사해 둔 폴더입니다. 화면 출력 라이브러리(raylib, OpenGL ES 등)는 파이 것과 똑같아야 해서, 크로스 컴파일할 때 이 폴더를 참고합니다.
- **raylib**: 화면에 도형과 글자를 그려 주는 라이브러리입니다. 뷰어 프로그램이 사용합니다.

## 만들어지는 프로그램

| 파일 | 하는 일 | raylib 필요 |
|---|---|---|
| `hello_hdmi` | 모니터에 사각형을 10초간 띄워 화면 출력이 되는지만 확인 | 예 |
| `pong_view` | 게임 상태를 읽어 HDMI 화면에 그리는 뷰어 | 예 |
| `pong_mock` | 하드웨어 없이 가짜 게임을 자동으로 돌림 (뷰어 테스트용) | 아니요 |
| `pong` | 진짜 게임 (매트릭스, LCD, 로터리 등 드라이버 필요) | 아니요 |

## 이 문서에서 쓰는 표시

- `[VM]`: VM 우분투 터미널에서 실행
- `[파이]`: 라즈베리 파이 터미널에서 실행 (모니터에 연결된 키보드나 SSH 접속)
- `<파이IP>`: 내 파이의 IP 주소로 바꿔서 입력 (예: `192.168.200.100`)
- `<사용자>`: 파이 로그인 이름으로 바꿔서 입력 (예: `hyun`)

---

## 0단계: 준비물 확인

**필요한 것**
- 라즈베리 파이 4 (64비트 라즈베리 파이 OS)
- HDMI 모니터와 microHDMI 케이블
- VirtualBox 등에 설치된 우분투 VM
- VM과 파이가 같은 네트워크에 있을 것 (VM에서 `ping <파이IP>`가 되어야 함)

**모니터 연결**: 파이에는 microHDMI 단자가 두 개 있습니다. 반드시 **HDMI0(USB-C 전원 단자 바로 옆)**에 꽂고, 모니터를 켠 상태에서 파이 전원을 넣으세요.

### 0-1. 파이 정보 확인

```sh
[파이] uname -m
```
CPU 종류를 출력합니다. `aarch64`가 나와야 합니다(64비트 OS). `armv7l`이 나오면 32비트 OS라서 이 문서의 `aarch64-linux-gnu-`를 `arm-linux-gnueabihf-`로 바꿔야 합니다.

```sh
[파이] hostname -I
```
파이의 IP 주소를 보여 줍니다. 앞으로 `<파이IP>` 자리에 이 값을 씁니다.

```sh
[파이] systemctl get-default
```
파이가 어떤 모드로 부팅하는지 보여 줍니다.
- `multi-user.target`: 콘솔(글자 화면)로 부팅합니다. 이 문서는 이 모드를 기준으로 합니다.
- `graphical.target`: 데스크톱으로 부팅합니다. 데스크톱이 화면을 차지하고 있어서 뷰어가 화면을 잡지 못합니다. 아래 명령으로 콘솔 부팅으로 바꾸세요.

```sh
[파이] sudo systemctl set-default multi-user.target   # 다음 부팅부터 콘솔 모드로
[파이] sudo reboot                                    # 재부팅
```
재부팅 후 **모니터에 로그인 글자 화면이 보이면** HDMI 출력이 정상입니다.

```sh
[파이] grep -n "vc4-kms-v3d" /boot/firmware/config.txt
```
GPU 드라이버(KMS) 설정이 켜져 있는지 확인합니다. `dtoverlay=vc4-kms-v3d` 줄이 나와야 합니다. 없거나 앞에 `#`이 붙어 있으면 `sudo nano /boot/firmware/config.txt`로 열어 `[all]` 아래에 그 줄을 넣고 재부팅하세요.

---

## 1단계: VM에 크로스 컴파일러 준비 (처음 한 번만)

```sh
[VM] sudo apt update
[VM] sudo apt install -y build-essential git rsync symlinks gcc-aarch64-linux-gnu
```
- `apt update`: 설치할 수 있는 프로그램 목록을 새로 받아 옵니다.
- `build-essential`: make, gcc 같은 기본 빌드 도구입니다.
- `git`: 소스 코드를 받는 도구입니다.
- `rsync`: 파이의 파일을 VM으로 복사하는 도구입니다(3단계에서 사용).
- `symlinks`: 복사한 파일의 바로가기(심볼릭 링크)를 고치는 도구입니다(3단계에서 사용).
- `gcc-aarch64-linux-gnu`: 파이(aarch64)용 실행 파일을 만드는 **크로스 컴파일러**입니다.

```sh
[VM] git clone <저장소 주소> ~/Pong_project
```
프로젝트 소스를 `~/Pong_project` 폴더로 받습니다. 이미 받았다면 건너뛰고, 대신 `cd ~/Pong_project && git pull`로 최신 상태로 맞추세요.

### 1-1. 크로스 컴파일 환경 변수 설정 (터미널을 새로 열 때마다)

```sh
[VM] source envsetup
```
수업 실습 때 쓴 `envsetup` 스크립트를 실행해 `ARCH`, `CROSS_COMPILE` 값을 설정합니다. 스크립트 경로는 각자 다를 수 있습니다.

`envsetup` 스크립트가 없다면 아래 두 줄로 직접 설정해도 같습니다.
```sh
[VM] export ARCH=arm64
[VM] export CROSS_COMPILE=aarch64-linux-gnu-
```
- `ARCH=arm64`: 만들 대상이 64비트 ARM이라고 알려 줍니다.
- `CROSS_COMPILE=aarch64-linux-gnu-`: Makefile이 `gcc` 대신 `aarch64-linux-gnu-gcc`를 쓰게 합니다.

```sh
[VM] echo $CROSS_COMPILE
```
설정이 됐는지 확인합니다. `aarch64-linux-gnu-`가 나와야 합니다. 아무것도 안 나오면 이 터미널에서 설정을 안 한 것입니다.

> 주의: 이 설정은 **그 터미널 창에서만** 유효합니다. 새 터미널을 열면 다시 해야 합니다.

---

## 2단계: 파이에 raylib 설치 (처음 한 번만)

raylib은 파이의 GPU 라이브러리와 맞물려야 해서 **파이에서 직접 한 번 빌드**합니다. 이건 라이브러리 설치라서 이 단계만 파이에서 하고, 우리 프로그램은 VM에서 크로스 컴파일합니다.

```sh
[파이] sudo apt update
[파이] sudo apt install -y build-essential git rsync libdrm-dev libegl1-mesa-dev libgles2-mesa-dev libgbm-dev
```
raylib을 빌드하는 데 필요한 도구와 화면 출력 라이브러리를 설치합니다.
- `libdrm-dev`: 데스크톱 없이 HDMI에 직접 출력할 때 쓰는 라이브러리(DRM)
- `libegl1-mesa-dev`, `libgles2-mesa-dev`: GPU로 그림을 그리는 라이브러리(EGL, OpenGL ES)
- `libgbm-dev`: GPU가 그린 화면을 HDMI로 넘겨 주는 라이브러리

```sh
[파이] cd ~
[파이] git clone --depth 1 https://github.com/raysan5/raylib.git
```
raylib 소스를 받습니다. `--depth 1`은 최신 코드만 받아서 다운로드를 빠르게 합니다.

> 참고: raylib 5.5 버전(`-b 5.5`)은 최신 파이 OS(Mesa 26)에서 `Failed to find a suitable EGL config` 에러가 나서 최신 코드(master)를 씁니다.

```sh
[파이] cd raylib/src
[파이] make PLATFORM=PLATFORM_DRM
```
raylib을 **DRM 방식**(데스크톱 없이 HDMI에 직접 출력)으로 빌드합니다. 몇 분 걸립니다.

```sh
[파이] sudo make install
```
빌드한 raylib을 시스템에 설치합니다. `/usr/local/lib/libraylib.a`와 `/usr/local/include/raylib.h`가 생깁니다.

---

## 3단계: VM에 sysroot 만들기 (처음 한 번만)

파이의 헤더와 라이브러리를 VM으로 복사합니다. 크로스 컴파일할 때 "파이에 이런 라이브러리가 있다"는 걸 알려 주는 용도입니다.

```sh
[VM] mkdir -p ~/pi-sysroot/usr
```
복사본을 넣을 폴더를 만듭니다. `-p`는 중간 폴더까지 한 번에 만들고, 이미 있으면 그냥 넘어갑니다.

```sh
[VM] rsync -avz --delete <사용자>@<파이IP>:/usr/include ~/pi-sysroot/usr/
[VM] rsync -avz --delete <사용자>@<파이IP>:/usr/lib     ~/pi-sysroot/usr/
[VM] rsync -avz --delete <사용자>@<파이IP>:/usr/local   ~/pi-sysroot/usr/
```
파이의 폴더 세 개를 VM으로 복사합니다. 명령마다 파이 비밀번호를 묻습니다.
- `/usr/include`: 헤더 파일(`.h`)
- `/usr/lib`: 라이브러리 파일(`.so`, `.a`). 1~2GB라 처음엔 오래 걸립니다.
- `/usr/local`: 2단계에서 설치한 raylib
- 옵션 뜻: `-a` 권한·링크 그대로 복사, `-v` 진행 상황 출력, `-z` 압축해서 전송, `--delete` 파이에서 지워진 파일은 VM에서도 지움

```sh
[VM] ln -sfn usr/lib ~/pi-sysroot/lib
```
최신 파이 OS는 `/lib`가 `/usr/lib`를 가리키는 바로가기입니다. sysroot에도 같은 바로가기를 만듭니다.

```sh
[VM] symlinks -rc ~/pi-sysroot
```
복사한 바로가기 중 `/usr/lib/...`처럼 **절대 경로**로 된 것은 VM 자신의 `/usr/lib`를 가리키게 되어 잘못 연결됩니다. 이 명령은 그런 바로가기를 sysroot 안을 가리키는 상대 경로로 고칩니다.

> 파이에 라이브러리를 새로 설치하거나 raylib을 다시 설치했다면 3단계의 rsync를 다시 하세요. 두 번째부터는 바뀐 파일만 받아서 빠릅니다.

---

## 4단계: VM에서 크로스 컴파일

```sh
[VM] cd ~/Pong_project/viewer
[VM] make clean
```
뷰어 폴더로 이동해 예전 빌드 결과를 지웁니다. 다른 설정으로 빌드한 파일이 섞이지 않게 하려는 것입니다.

```sh
[VM] make PLATFORM=DRM SYSROOT=~/pi-sysroot
```
뷰어 프로그램 4개(`hello_hdmi`, `pong_view`, `pong_mock`, `pong_bridge`)를 파이용으로 빌드합니다.
- `PLATFORM=DRM`: 데스크톱 없이 HDMI에 직접 출력하는 방식으로 빌드합니다.
- `SYSROOT=~/pi-sysroot`: 3단계에서 만든 파이 라이브러리 복사본을 참고합니다.

```sh
[VM] file hello_hdmi pong_view pong_mock
```
만들어진 파일이 어떤 CPU용인지 보여 줍니다. 모두 `ARM aarch64`가 나와야 합니다. `x86-64`가 나오면 1-1단계의 환경 변수 설정을 안 한 것입니다.

진짜 게임까지 테스트하려면 게임도 빌드합니다(6-4단계에서 사용).
```sh
[VM] cd ~/Pong_project/app
[VM] make clean && make
```
게임 실행 파일 `pong`을 만듭니다. `&&`는 앞 명령이 성공했을 때만 뒤 명령을 실행하라는 뜻입니다.

---

## 5단계: 파이로 복사

```sh
[VM] ssh <사용자>@<파이IP> "mkdir -p ~/pong_test"
```
파이에 접속해 실행 파일을 넣을 폴더 `~/pong_test`를 만듭니다.

> `mkdir: cannot create directory ... File exists`가 나오면, 같은 이름의 **파일**이 이미 있다는 뜻입니다. 다른 폴더 이름을 쓰세요.

```sh
[VM] cd ~/Pong_project
[VM] scp viewer/hello_hdmi viewer/pong_view viewer/pong_mock app/pong <사용자>@<파이IP>:~/pong_test/
```
VM의 실행 파일 4개를 파이의 `~/pong_test` 폴더로 복사합니다. 경로가 `viewer/...`, `app/...`로 시작하므로 반드시 프로젝트 최상위 폴더(`~/Pong_project`)에서 실행하세요.

---

## 6단계: 파이에서 렌더링 테스트

아래 순서대로 하나씩 확인하세요. 앞 단계가 안 되면 다음 단계도 안 됩니다.

```sh
[파이] cd ~/pong_test
```
실행 파일을 복사한 폴더로 이동합니다.

### 6-1. 화면 출력 확인 (`hello_hdmi`)

```sh
[파이] sudo ./hello_hdmi
```
모니터에 사각형을 10초 동안 띄웁니다. `sudo`는 GPU와 화면 장치(`/dev/dri`)에 접근하려고 관리자 권한으로 실행하는 것입니다.

**성공하면**: 모니터에 하늘색 사각형이 좌우로 움직이고 `raylib OK`가 보입니다. 10초 뒤 터미널에 `해상도 1920 x 1080, 평균 60.0 FPS` 비슷한 줄이 찍힙니다.

### 6-2. 가짜 게임으로 뷰어 확인 (`pong_mock` + `pong_view`)

```sh
[파이] ./pong_mock &
```
가짜 게임을 **백그라운드**로 실행합니다. 끝에 붙은 `&` 덕분에 바로 다음 명령을 입력할 수 있습니다. 하드웨어 없이 진짜 게임 규칙으로 1P(EASY)가 자동으로 플레이되고, 게임 상태를 공유 메모리(`/dev/shm/pong_view`)에 씁니다.
- `./pong_mock 2p`: 2인용 모드로 실행
- `./pong_mock 1p 2`: 1인용, 레벨 2로 실행

```sh
[파이] sudo ./pong_view
```
공유 메모리에서 게임 상태를 읽어 HDMI 전체 화면으로 그립니다.

**성공하면**: 모니터에 경기장, 패들, 움직이는 공이 보입니다. **ESC**를 누르면 끝납니다.

```sh
[파이] pkill pong_mock
```
백그라운드로 돌던 가짜 게임을 끕니다.

### 6-3. 화면 방향 맞추기 (매트릭스가 연결된 경우)

실제 LED 매트릭스는 세로로 세워 두기 때문에, 모니터 화면도 같은 방향으로 보이게 맞춰야 합니다. 매트릭스 드라이버를 올리고 방향 테스트를 하는 방법은 [drivers/matrix/README.md](../drivers/matrix/README.md)를 참고하세요. 매트릭스에 보이는 (0,0) 칸의 위치를 보고 아래처럼 방향 코드를 바꿔 가며 실행합니다.

```sh
[파이] ./pong_mock &
[파이] sudo ./pong_view --orient BL-v
```
`--orient` 뒤의 코드로 화면 방향을 정합니다. `TL`(왼쪽 위), `TR`(오른쪽 위), `BL`(왼쪽 아래), `BR`(오른쪽 아래) 중 (0,0)이 보이는 곳을 고르고, 세로로 세웠으면 `-v`를 붙입니다. 기본값은 `TR-v`입니다. 맞는 코드를 찾으면 `viewer/render.h`의 `ORIENT_DEFAULT`를 그 값으로 바꿔 두세요.

### 6-4. 진짜 게임과 함께 (드라이버가 모두 준비된 경우)

진짜 게임 `pong`은 `/dev/matrix`, `/dev/lcd`, `/dev/led`, `/dev/buzzer`, `/dev/rotary0`, `/dev/rotary1` 장치를 씁니다. 각 드라이버(`.ko`)를 먼저 `sudo insmod`로 올려 두세요(각 `drivers/*/` 폴더 참고).

```sh
[파이] sudo ./pong
```
**터미널 1**에서 진짜 게임을 실행합니다. 매트릭스·LCD·LED에는 게임이 직접 그리고, 게임 상태는 공유 메모리에도 씁니다.

```sh
[파이] sudo ./pong_view
```
**터미널 2**(SSH로 하나 더 접속)에서 뷰어를 실행합니다. 매트릭스와 모니터에 같은 게임이 보이면 성공입니다. 게임을 끄면 모니터에 `GAME NOT RUNNING`이 뜹니다.

---

## 문제가 생기면

| 증상 | 원인 | 해결 |
|---|---|---|
| `aarch64-linux-gnu-gcc: not found` | 크로스 컴파일러 미설치 | 1단계 `apt install` |
| `file` 결과가 `x86-64` | 환경 변수 미설정 | 1-1단계 다시, `echo $CROSS_COMPILE` 확인 |
| `raylib.h: No such file` | 파이에 raylib 미설치 또는 sysroot 복사 누락 | 2단계 `sudo make install` 후 3단계 rsync 다시 |
| `cannot find -lGLESv2`, `-lgbm` 등 | sysroot 바로가기가 깨짐 | 3단계 `symlinks -rc` 다시 |
| 파이에서 `GLIBC_2.xx not found` | sysroot가 지금 파이와 다름 | 3단계 rsync 다시 |
| 파이에서 `Exec format error` | 파이용이 아닌 파일 | 4단계 `file`로 확인 |
| `No suitable DRM connector found` | HDMI 출력이 꺼져 있음 | 모니터를 HDMI0에 꽂고, 켠 상태로 재부팅. 콘솔 글자가 보이는지 확인 |
| `Failed to find a suitable EGL config` | raylib 5.5와 최신 Mesa가 맞지 않음 | 2단계를 master로 다시 설치 → 3단계 rsync → 4단계 다시 빌드 |
| `DISPLAY: Failed to ...`, 화면을 못 잡음 | 데스크톱이 실행 중 | `sudo systemctl stop lightdm` 또는 0-1단계대로 콘솔 부팅 |
| `Permission denied` (`/dev/dri`) | 권한 부족 | `sudo`로 실행 |
| `pong_view`에 `GAME NOT RUNNING` | 게임이나 `pong_mock`이 안 돌고 있음 | 6-2단계 `./pong_mock &` 먼저 |
| `mkdir: ... File exists` | 같은 이름의 파일이 있음 | 5단계에서 다른 폴더 이름 사용 |

GPU 상태를 직접 확인하고 싶으면 아래 명령을 실행하세요.
```sh
[파이] sudo apt install -y mesa-utils
[파이] sudo eglinfo -B -p gbm
```
`OpenGL ES profile renderer: V3D 4.2...`가 나오면 GPU는 정상입니다.
