/*
 * rotary.c — 로터리 엔코더 2개(1P, 2P)의 회전량과 누름 횟수를 세는 드라이버 (담당: 김준식)
 *
 *   /dev/rotary0 = 1P (CLK 19, DT 26, SW 21)
 *   /dev/rotary1 = 2P (CLK 16, DT 12, SW 20)
 *   1ms 타이머로 GPIO 레지스터를 직접 읽고, read() 하면 모인 값을 넘겨주고 0으로 비운다.
 *
 * =================== 로터리 엔코더 작동 원리 — 사전 지식 ===================
 *
 * 1. 로터리 엔코더의 핀 (CLK, DT, SW)
 *    - 돌리는 손잡이 + 누르는 버튼이 합쳐진 부품. 핀은 CLK, DT, SW, +(3.3V), GND
 *        CLK (= A) : 회전 신호 1
 *        DT  (= B) : 회전 신호 2. CLK 보다 1/4 주기 늦거나 빠름
 *        SW        : 손잡이를 눌렀는지 (평소 1, 누르면 0)
 *    - CLK, DT 두 개로 회전 방향과 칸 수를, SW 로 누름을 알아냄
 *
 * 2. 쿼드러처(Quadrature, 90° 위상차) 신호 — 왜 회전 신호가 2개인가
 *    - 신호가 하나뿐이면 "돌았다"는 건 알지만 어느 방향인지는 모름
 *      그래서 접점 두 개를 1/4 주기 어긋나게 붙여 둠
 *    - 누가 먼저 바뀌는지 → 방향,  몇 번 바뀌었는지 → 돌린 양
 *        시계    (CLK 먼저): (CLK,DT) 11 → 01 → 00 → 10 → 11
 *        반시계  (DT 먼저) : (CLK,DT) 11 → 10 → 00 → 01 → 11
 *    - 한 번에 한 비트만 바뀜(그레이 코드) → 두 비트가 동시에 바뀌면 노이즈로 보고 무시
 *    - "딸깍" 한 칸 = 상태 4번 변화 → steps_per_detent(기본 4) 번 모이면 delta ±1
 *
 * 3. 방향 판별: prev 와 qdec 표
 *    - CLK, DT 를 2비트 하나로 묶음: (CLK << 1 | DT) → 0~3  (read_ab)
 *    - prev(직전 상태) 와 cur(현재 상태) 로 qdec[prev * 4 + cur] 를 찾음 qdec = 쿼드러처 디코더, 직전상태와 현재 상태를 넣으면 회전 방향을 얼려줌.
 *        +1 = 시계,  -1 = 반시계,  0 = 변화 없음 또는 두 비트 동시 변화(무시)
 *    - 현재 값 하나만으로는 방향을 모름 → "어디서 왔는지"(prev) 가 꼭 필요
 *    - 방향이 반대로 나오면 배선(CLK, DT)이 바뀐 것 → insmod ... invert=1
 *
 * 4. 입력 핀 설정: FSEL 000 + 내부 풀업
 *    - GPFSEL : 핀당 3비트, 000 = 입력. 레지스터 = pin / 10, 비트 = (pin % 10) * 3
 *    - GPIO_PUP_PDN : 핀당 2비트, 01 = 풀업. 레지스터 = pin / 16, 비트 = (pin % 16) * 2
 *    - 풀업이 없으면 접점이 떨어졌을 때 핀이 어디에도 안 붙어(플로팅) 0/1 을 마구 오감
 *    - 풀업 + 접점이 GND 로 붙는 구조 → 평소 1, 붙으면 0 (액티브 로우)
 *    - GPLEV0 (+0x34) : 핀 0~31 의 현재 값. 비트 n = GPIO n → 한 번 읽으면 6핀 모두 얻음
 *
 * 5. 누름(SW) 채터링 제거
 *    - 기계 스위치는 눌리는 순간 접점이 튀어 몇 ms 동안 1/0 을 오감 (바운스)
 *      그대로 세면 한 번 눌렀는데 여러 번으로 잡힘
 *    - 값이 debounce_ms(기본 20ms) 동안 계속 바뀐 상태여야 인정하고,
 *      1 → 0 으로 바뀔 때만 presses++
 *
 * 6. 폴링과 hrtimer
 *    - 핀 변화를 인터럽트로 받지 않고, 1ms(poll_us) 마다 GPLEV0 를 읽어서 확인 (폴링)
 *    - hrtimer : 마이크로초 단위로 정밀한 커널 타이머. 콜백(poll_fn) 은 인터럽트 문맥에서
 *      실행되므로 잠들면(sleep) 안 됨. HRTIMER_RESTART 를 돌려 주기적으로 반복
 *    - 너무 빨리 돌려 1ms 안에 두 단계를 건너뛰면 그 변화는 무시됨 → poll_us 를 줄이면 됨
 *
 * 7. 동시성: spinlock
 *    - 타이머(값 쌓기: delta++, presses++) 와 read(값 읽고 0 으로 비우기) 가
 *      enc[] 를 동시에 건드리면 돌린 칸이 사라질 수 있음 (CPU 4코어라 실제로 동시에 실행됨)
 *    - 타이머는 잠들 수 없는 곳이라 mutex 대신 spinlock
 *    - spin_lock_irqsave : 같은 CPU 에서 타이머가 끼어들어 생기는 데드락까지 막음
 *    - copy_to_user 는 잠들 수 있으므로 락을 푼 뒤에 호출
 *
 * 8. 캐릭터 디바이스 등록 (minor 2개)
 *    - alloc_chrdev_region : major 자동 배정 + minor 0~1 두 개만 확보
 *      (buzzer.c 의 register_chrdev 는 minor 256개를 통째로 잡는 옛 방식)
 *    - cdev_init + cdev_add : file_operations(open, read) 를 그 번호에 연결
 *    - device_create 를 두 번 → /dev/rotary0, /dev/rotary1
 *    - open 에서 iminor(inode) 로 1P/2P 를 구분해 file->private_data 에 저장
 *
 * 9. 응용 ↔ 드라이버 인터페이스
 *    - read(fd, &data, sizeof(struct rotary_data)) — 구조체는 include/pong_dev.h
 *        data.delta   : 마지막 read 이후 돌린 칸 수 (+ 시계, - 반시계)
 *        data.pressed : 마지막 read 이후 누른 횟수
 *    - 읽으면 0 으로 비워지므로 응용은 "그동안 바뀐 양" 만 받음
 *
 * 10. 모듈 파라미터 (insmod rotary.ko 이름=값)
 *    - steps_per_detent(4), invert(0), poll_us(1000), debounce_ms(20)
 *    - 권한 0444 → /sys/module/rotary/parameters/ 에서 읽기만 가능 (실행 중 변경 불가)
 *    - 하드웨어마다 다를 수 있는 값이라 다시 컴파일하지 않고 보드에서 바로 조정
 * ==========================================================================
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>   // class_create, device_create — /dev/rotary0, 1 자동 생성
#include <linux/io.h>       // ioremap, ioread32, iowrite32 — 레지스터 접근
#include <linux/hrtimer.h>  // hrtimer — 1ms 마다 핀을 읽는 정밀 타이머
#include <linux/ktime.h>    // ktime_t, ns_to_ktime — 타이머 시간 단위
#include <linux/spinlock.h> // spinlock — 타이머와 read 의 동시 접근 막기
#include <linux/uaccess.h>  // copy_to_user — 커널 값을 응용에 복사

#include "pong_dev.h"       // struct rotary_data — 응용과 같이 쓰는 약속

#define DEVICE_NAME "rotary" // /dev/rotary0, /dev/rotary1 이름의 앞부분
#define NUM_ROTARY  2        /* 1P, 2P */ // 엔코더 개수 = minor 번호 개수


/* BCM2711(라즈베리 파이 4) GPIO 레지스터 주소 */
#define GPIO_BASE        0xFE200000
#define GPIO_SIZE        0xF4        /* 풀업 레지스터까지 포함한 크기 */

#define GPFSEL0          0x00  /* 기능 선택, 핀당 3비트 (000 = 입력) */
#define GPLEV0           0x34  /* 핀 값, 비트 n = GPIO n */
#define GPIO_PUP_PDN0    0xE4  /* 풀업/풀다운, 핀당 2비트 (01 = 풀업) */

/* 핀 번호, 인덱스 0 = 1P, 1 = 2P */
static const int clk_pin[NUM_ROTARY] = { 19, 16 };
static const int dt_pin[NUM_ROTARY]  = { 26, 12 };
static const int sw_pin[NUM_ROTARY]  = { 21, 20 };   /* 평소 1, 누르면 0 */


/* insmod 할 때 바꿀 수 있는 값 */

/* 딸깍 한 칸에 상태가 바뀌는 횟수 */
static int steps_per_detent = 4;
module_param(steps_per_detent, int, 0444); // sudo insmod rotary.ko steps_per_detent=2// 한칸에 두번바뀌는? invert=1 debounce_ms=30   # 여러 개 한꺼번에설정 입맛에 맞게 설정 가눙.
MODULE_PARM_DESC(steps_per_detent, "딸깍 한 칸당 상태 변화 수 (기본 4)");

/* 회전 방향이 반대로 나올 때 1 */
static bool invert;
module_param(invert, bool, 0444);
MODULE_PARM_DESC(invert, "회전 방향 반전 (배선에 따라 반대로 나올 때 1)");

/* 핀을 읽는 주기 (us) */
static int poll_us = 1000;
module_param(poll_us, int, 0444);
MODULE_PARM_DESC(poll_us, "폴링 주기 마이크로초 (기본 1000 = 1ms)");

/* 누름을 인정하기까지 값이 유지돼야 하는 시간 (ms) */
static int debounce_ms = 20;
module_param(debounce_ms, int, 0444);
MODULE_PARM_DESC(debounce_ms, "노브 누름 채터링 제거 시간 ms (기본 20)");

static int sw_ticks;   /* debounce_ms 를 타이머 횟수로 바꾼 값 */ // 예: 20ms / 1ms = 20번


struct rotary {
	u8  prev;      /* 직전 상태 (CLK << 1 | DT) */ // 바로 직전에 읽었던 CLK, DT값을 2비트로 묶어 저장 해놓음.
	int sub;       /* 한 칸이 되기 전까지 모인 상태 변화 */
	int delta;     /* 마지막 read 이후 돌린 칸 수 */
	u8  sw_state;  /* 채터링을 거른 스위치 상태 */
	int sw_cnt;    /* 다른 값이 연속으로 읽힌 횟수 */
	int presses;   /* 마지막 read 이후 누른 횟수 */
};

static struct rotary enc[NUM_ROTARY]; // enc[0] = 1P, enc[1] = 2P 의 상태

/* 타이머와 read 가 enc[] 를 동시에 건드리지 않게 막는다 */
static DEFINE_SPINLOCK(enc_lock); // 둘이 같은 변수를 동시에 읽고 쓰지 않도록 막음.
// spin_lock_irqsave(&enc_lock, flags);        // 🔒 잠금
// data.delta = enc[minor].delta;              // 읽고
// enc[minor].delta = 0;                       // 비우기
// data.pressed = enc[minor].presses;
// enc[minor].presses = 0;
// spin_unlock_irqrestore(&enc_lock, flags);   // 🔓 해제


static void __iomem *gpio;  // GPIO 영역 전체를 ioremap 한 시작 주소 (여기 + 오프셋으로 레지스터 접근)
static dev_t rotary_devt;   /* 커널이 배정해 준 장치 번호 */ // major + 첫 minor(0) 를 합친 값
static struct cdev rotary_cdev;    // 장치 번호와 file_operations 를 잇는 커널 객체
static struct class *rotary_class; // /sys/class/rotary — device_create 의 부모
static struct hrtimer poll_timer;  // 1ms 마다 poll_fn 을 부르는 타이머
static ktime_t poll_period;        // 타이머 주기 (poll_us 를 ktime 으로 바꾼 값)


/* 직전 상태와 현재 상태로 회전 방향을 찾는 표 (+1 시계, -1 반시계, 0 무시) */
static const s8 qdec[16] = {
	/* 현재:  00  01  10  11 */
	/* 직전 00 */  0, -1,  1,  0,
	/* 직전 01 */  1,  0,  0, -1,
	/* 직전 10 */ -1,  0,  0,  1,
	/* 직전 11 */  0,  1, -1,  0,
};


/* 핀을 입력으로 설정한다 */
static void gpio_set_input(int pin)
{
	u32 off = GPFSEL0 + (pin / 10) * 4; // 담당 GPFSEL 레지스터 (핀 10개당 1개, 4바이트씩). 예: 19 → 0x04 = GPFSEL1
	u32 v = ioread32(gpio + off); // 그 GPFSEL 의 현재 값 읽기 (다른 핀 9개의 설정을 지키려고 먼저 읽음)

	v &= ~(7u << ((pin % 10) * 3)); // 이 핀의 3비트 칸만 000(입력)으로 지움 (나머지 칸은 그대로 → 다른 기기 핀 유지). 예: 19 → 비트 27~29
	iowrite32(v, gpio + off); // 고친 값을 레지스터에 다시 씀 (써야 실제 핀에 적용됨)
}

/* 핀에 내부 풀업을 켠다 */
static void gpio_set_pullup(int pin)
{
	u32 off = GPIO_PUP_PDN0 + (pin / 16) * 4; // 담당 풀업 레지스터 (핀 16개당 1개). 예: 19 → 0xE8 = GPIO_PUP_PDN1
	u32 shift = (pin % 16) * 2;               // 레지스터 안에서 이 핀 칸의 시작 비트 (핀당 2비트). 예: 19 → 6
	u32 v = ioread32(gpio + off);             // 현재 값 읽기 (다른 핀의 풀업 설정을 지키려고)

	v &= ~(3u << shift);      // 이 핀의 2비트 칸을 00 으로 지움 (10 이 남아 있으면 OR 만으로는 01 이 안 됨)
	v |=  (1u << shift);      // 01 = 풀업 넣기 (00 = 없음, 10 = 풀다운)
	iowrite32(v, gpio + off); // 다시 씀 → 접점이 떨어져 있으면 1 로 읽힘
}

/* i번째 엔코더의 CLK, DT 값을 2비트로 묶는다 */
static u8 read_ab(u32 lev, int i)
{
	int clk = (lev >> clk_pin[i]) & 1; // GPLEV0 에서 CLK 핀 비트만 꺼냄 (0 또는 1)
	int dt  = (lev >> dt_pin[i]) & 1;  // GPLEV0 에서 DT 핀 비트만 꺼냄 (0 또는 1)

	return clk * 2 + dt; // CLK 를 위 비트, DT 를 아래 비트로 → 0~3 (= CLK << 1 | DT). qdec 표의 인덱스로 쓰려고
}


/* 1ms 마다 불려서 회전과 누름을 센다 */
static enum hrtimer_restart poll_fn(struct hrtimer *t)
{
	u32 lev = ioread32(gpio + GPLEV0);   /* 모든 핀을 한 번에 읽는다 */ // 비트 n = GPIO n 의 현재 값. 같은 순간 값이라 CLK·DT 가 어긋나지 않음
	unsigned long flags; // spin_lock_irqsave 가 인터럽트 상태를 저장해 둘 곳
	int i;

	spin_lock_irqsave(&enc_lock, flags); // 🔒 read 가 enc[] 를 동시에 건드리지 못하게 잠금
	for (i = 0; i < NUM_ROTARY; i++) {   // 1P, 2P 엔코더를 차례로 처리
		struct rotary *e = &enc[i];       // 이번 엔코더의 상태 (줄여 쓰려고 포인터로 받음)
		u8 cur = read_ab(lev, i);         // 지금 (CLK, DT) 상태 0~3
		u8 sw  = (lev >> sw_pin[i]) & 1;  // 지금 SW 값 (평소 1, 누르면 0)
		s8 step;                          // 이번 변화의 방향 (+1, -1, 0)

		/* 누름: 값이 sw_ticks 번 연속 바뀌어야 인정하고, 1 -> 0 일 때만 센다 */
		if (sw != e->sw_state) {           // 인정된 상태와 다른 값이 읽혔으면
			e->sw_cnt++;                   // 연속으로 다른 횟수 +1
			if (e->sw_cnt >= sw_ticks) {   // debounce_ms 동안 계속 달랐으면 → 진짜 바뀐 것
				e->sw_state = sw;          // 새 상태로 인정
				e->sw_cnt = 0;             // 카운트 초기화 (다음 변화는 처음부터 다시 세려고)
				if (sw == 0)               // 1 → 0 (눌림) 일 때만
					e->presses++;          // 누른 횟수 +1 (뗄 때는 세지 않음)
			}
		} else {                           // 인정된 상태와 같은 값이면
			e->sw_cnt = 0;                 // 잠깐 튄 것(채터링) → 카운트 버림
		}

		/* 회전 */
		if (cur == e->prev)  // (CLK, DT) 가 그대로면
			continue;        // 회전 처리 건너뛰고 다음 엔코더로 (변화가 없으면 계산할 게 없음)

		step = qdec[e->prev * 4 + cur]; // 표[직전][현재] 로 방향 찾기
		e->prev = cur;                  // 다음 비교를 위해 지금 상태 저장
		if (invert)                     // insmod 에서 invert=1 이면
			step = -step;               // 방향 뒤집기 (CLK, DT 배선이 바뀐 경우)

		/* 상태 변화가 steps_per_detent 번 모이면 한 칸 */
		e->sub += step;                           // 한 칸이 되기 전까지 변화를 모음 (한두 단계 흔들린 노이즈로 칸이 오르지 않게)
		if (e->sub >= steps_per_detent) {         // 시계 방향으로 4번(기본) 모였으면
			e->delta++;                           // 딸깍 1칸 (+)
			e->sub -= steps_per_detent;           // 쓴 만큼 빼기 (0 으로 지우면 넘친 변화가 사라짐)
		} else if (e->sub <= -steps_per_detent) { // 반시계 방향으로 4번 모였으면
			e->delta--;                           // 딸깍 1칸 (-)
			e->sub += steps_per_detent;           // 쓴 만큼 되돌리기 (위와 같은 이유)
		}
	}
	spin_unlock_irqrestore(&enc_lock, flags); // 🔓 잠금 해제 + 인터럽트 상태 복원

	hrtimer_forward_now(t, poll_period); // 다음 실행 시각 = 지금 + poll_period (지금 기준이라 늦게 돌아도 밀린 실행이 몰리지 않음)
	return HRTIMER_RESTART;              // 타이머를 계속 반복 (NORESTART 면 한 번으로 끝)
}


/* 마이너 번호로 1P, 2P 를 구분해 저장한다 */
static int rotary_open(struct inode *inode, struct file *file)
{
	int minor = iminor(inode); // 연 파일의 minor 번호 (rotary0 → 0, rotary1 → 1)

	if (minor >= NUM_ROTARY)   // 없는 장치 번호면 (그대로 두면 enc[minor] 가 배열 밖을 건드림)
		return -ENODEV;        // "그런 장치 없음" 에러

	file->private_data = (void *)(long)minor; // 이번 open 에 minor 를 붙여 둠 → read 에서 꺼내 씀
	return 0;                                 // 열기 성공
}

/* 모인 회전량과 누름 횟수를 넘겨주고 0으로 비운다 */
static ssize_t rotary_read(struct file *file, char __user *buf,
			   size_t len, loff_t *off)
{
	int minor = (int)(long)file->private_data; // open 때 저장한 1P/2P 번호 꺼내기
	struct rotary_data data;                   // 응용에 돌려줄 값 (delta, pressed)
	unsigned long flags;                       // 인터럽트 상태 저장용

	if (len < sizeof(data))  // 응용의 버퍼가 구조체보다 작으면 (다 담을 수 없어 응용 메모리를 넘어 씀)
		return -EINVAL;      // "잘못된 인자" 에러

	spin_lock_irqsave(&enc_lock, flags);  // 🔒 타이머가 동시에 쌓지 못하게 잠금
	data.delta = enc[minor].delta;        // 돌린 칸 수 읽고
	enc[minor].delta = 0;                 // 비우기 (다음 read 에는 그 뒤에 돌린 양만 주려고)
	data.pressed = enc[minor].presses;    // 누른 횟수 읽고
	enc[minor].presses = 0;               // 비우기 (같은 누름을 두 번 세지 않게)
	spin_unlock_irqrestore(&enc_lock, flags); // 🔓 해제 (copy_to_user 는 잠들 수 있어서 락 밖에서)

	if (copy_to_user(buf, &data, sizeof(data))) // 커널 data → 응용 buf 로 복사
		return -EFAULT;                         // 응용 주소가 잘못됐으면 에러
	return sizeof(data);                        // 성공: 넘겨준 바이트 수
}

static const struct file_operations rotary_fops = {
	.owner = THIS_MODULE,  // 사용 중에 rmmod 되지 않게 모듈 참조를 잡아 줌
	.open  = rotary_open,  // open()  → rotary_open
	.read  = rotary_read,  // read()  → rotary_read  (write, ioctl 은 없음)
};


static int __init rotary_init(void)
{
	u32 lev;     // 시작할 때 읽을 핀 값
	int i, ret;  // 반복 변수, 에러 코드

	if (steps_per_detent < 1)  // 파라미터가 이상한 값이면 바로잡기
		steps_per_detent = 1;  //   (0 이면 나눗셈·비교가 망가짐)
	if (poll_us < 100)         // 너무 짧은 주기는 CPU 를 잡아먹으므로
		poll_us = 100;         //   최소 100us
	if (debounce_ms < 0)       // 음수 시간은 말이 안 되므로
		debounce_ms = 0;       //   0 으로
	sw_ticks = debounce_ms * 1000 / poll_us; // ms → 타이머 횟수 (20ms / 1000us = 20번)
	if (sw_ticks < 1)          // 최소 1번은 확인 (debounce 를 짧게 줘도 나눗셈 결과가 0 이 되지 않게)
		sw_ticks = 1;

	gpio = ioremap(GPIO_BASE, GPIO_SIZE); // GPIO 레지스터 영역 전체(0xF4 바이트)를 한 번에 매핑 (FSEL·LEV·풀업 레지스터를 모두 쓰므로)
	if (!gpio)                            // 매핑 실패면
		return -ENOMEM;                   // 아직 만든 게 없으니 바로 에러 반환

	/* 핀 6개를 입력 + 풀업으로 설정한다 */
	for (i = 0; i < NUM_ROTARY; i++) {
		gpio_set_input(clk_pin[i]);   // CLK → 입력 (핀 값을 읽어야 하므로)
		gpio_set_input(dt_pin[i]);    // DT  → 입력
		gpio_set_input(sw_pin[i]);    // SW  → 입력
		gpio_set_pullup(clk_pin[i]);  // CLK → 풀업 (접점이 떨어졌을 때 플로팅 방지)
		gpio_set_pullup(dt_pin[i]);   // DT  → 풀업
		gpio_set_pullup(sw_pin[i]);   // SW  → 풀업 (평소 1, 누르면 0)
	}

	/* 시작 상태를 읽어 둔다 */
	lev = ioread32(gpio + GPLEV0);    // 모든 핀의 현재 값 (시작 기준값을 잡으려고)
	for (i = 0; i < NUM_ROTARY; i++) {
		enc[i].prev  = read_ab(lev, i);              // 지금 (CLK, DT) 를 직전 상태로 → 첫 타이머에서 가짜 회전 방지
		enc[i].sub   = 0;                            // 모인 변화 없음
		enc[i].delta = 0;                            // 돌린 칸 없음
		enc[i].sw_state = (lev >> sw_pin[i]) & 1;    // 지금 SW 값을 인정된 상태로 → 가짜 누름 방지
		enc[i].sw_cnt   = 0;                         // 채터링 카운트 없음
		enc[i].presses  = 0;                         // 누른 횟수 없음
	}

	/* 메이저 번호는 커널에게 자동으로 배정받는다 (마이너 0~1) */
	ret = alloc_chrdev_region(&rotary_devt, 0, NUM_ROTARY, DEVICE_NAME); // (결과 저장할 곳, 첫 minor, 개수, 이름). 자동 배정이라 번호 충돌이 없고 minor 2개만 차지
	if (ret)                 // 실패하면
		goto err_unmap;      // ioremap 만 되돌림

	cdev_init(&rotary_cdev, &rotary_fops);                  // cdev 에 file_operations 연결
	ret = cdev_add(&rotary_cdev, rotary_devt, NUM_ROTARY);  // 커널에 등록 → 이제 open/read 가 이 드라이버로 옴
	if (ret)                 // 실패하면
		goto err_region;     // 번호 반납 → ioremap 해제

	rotary_class = class_create(DEVICE_NAME); // /sys/class/rotary 생성 (있어야 device_create 로 /dev 파일이 자동으로 생김)
	if (IS_ERR(rotary_class)) {               // 에러 포인터면
		ret = PTR_ERR(rotary_class);          // 에러 코드 꺼내기
		goto err_cdev;                        // cdev 삭제 → 번호 반납 → ioremap 해제
	}
	for (i = 0; i < NUM_ROTARY; i++)          // minor 0, 1 에 대해
		device_create(rotary_class, NULL, MKDEV(MAJOR(rotary_devt), i),
			      NULL, DEVICE_NAME "%d", i);         // /dev/rotary0, /dev/rotary1 생성

	poll_period = ns_to_ktime((u64)poll_us * 1000);                         // us → ns → ktime (곱셈 넘침 막으려고 u64)
	hrtimer_setup(&poll_timer, poll_fn, CLOCK_MONOTONIC, HRTIMER_MODE_REL); // 타이머 준비: 만료되면 poll_fn 호출, 상대 시간 기준
	hrtimer_start(&poll_timer, poll_period, HRTIMER_MODE_REL);              // 지금부터 poll_period 뒤에 첫 실행

	pr_info("rotary: loaded (major %d, minor 0-1, poll %dus, %d steps/detent, debounce %dms%s)\n",
		MAJOR(rotary_devt), poll_us, steps_per_detent, debounce_ms, invert ? ", inverted" : ""); // 적용된 설정을 dmesg 에 기록 (insmod 파라미터가 제대로 들어갔는지 확인용)
	return 0; // 적재 성공

err_cdev:                                               // class_create 실패 시 여기부터 (실패 전까지 만든 것만 역순으로 되돌려 커널에 찌꺼기를 남기지 않음)
	cdev_del(&rotary_cdev);                             //   cdev 등록 해제
err_region:                                             // cdev_add 실패 시 여기부터
	unregister_chrdev_region(rotary_devt, NUM_ROTARY);  //   장치 번호 반납
err_unmap:                                              // 번호 할당 실패 시 여기부터
	iounmap(gpio);                                      //   레지스터 매핑 해제
	return ret;                                         // 에러 코드 반환 → insmod 실패
}

/* 타이머를 먼저 멈추고, 적재의 반대 순서로 정리한다 */
static void __exit rotary_exit(void)
{
	int i;

	hrtimer_cancel(&poll_timer); // 타이머부터 멈춤 (실행 중이면 끝날 때까지 기다림) → 아래에서 iounmap 한 뒤 접근하는 사고 방지
	for (i = 0; i < NUM_ROTARY; i++)
		device_destroy(rotary_class, MKDEV(MAJOR(rotary_devt), i)); // /dev/rotary0, 1 삭제 (class 안에 든 장치부터 지워야 class 를 지울 수 있음)
	class_destroy(rotary_class);                        // /sys/class/rotary 삭제
	cdev_del(&rotary_cdev);                             // cdev 등록 해제
	unregister_chrdev_region(rotary_devt, NUM_ROTARY);  // 장치 번호 반납
	iounmap(gpio);                                      // 레지스터 매핑 해제 (커널 가상 주소 공간 반납)
	pr_info("rotary: unloaded\n");                      // dmesg 기록
}

module_init(rotary_init); // insmod 때 rotary_init 실행
module_exit(rotary_exit); // rmmod 때 rotary_exit 실행

MODULE_LICENSE("GPL");    // GPL 라이선스 (아니면 일부 커널 함수를 못 씀 + 커널 tainted 경고)
MODULE_AUTHOR("Kim Junsik");
MODULE_DESCRIPTION("Pong Arena rotary encoder + push switch driver (BCM2711 register polling)");
