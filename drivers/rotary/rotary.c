// SPDX-License-Identifier: GPL-2.0
/*
 * ============================================================================
 *  rotary.c — 로터리 엔코더 커널 드라이버 (담당: 김준식)
 *  관련 요구사항: F-01·F-06 (눌러서 결정), F-03 (로터리로 패들 이동),
 *               N-02 (약 1ms 주기로 읽기)
 * ============================================================================
 *
 * [이 드라이버가 하는 일]
 *   1P·2P 로터리 엔코더 2개가 "어느 방향으로 몇 칸" 돌았는지, 그리고
 *   노브를 "몇 번 눌렀는지"(SW) 세어 두었다가, 응용 프로그램이 read() 하면 넘겨준다.
 *   버튼을 따로 달 자리가 없어서 로터리 누름을 버튼으로 쓴다.
 *
 * [장치 파일]
 *   /dev/rotary0 : 1P 엔코더  (CLK = GPIO19, DT = GPIO26, SW = GPIO21)
 *   /dev/rotary1 : 2P 엔코더  (CLK = GPIO16, DT = GPIO12, SW = GPIO20)
 *
 *   메이저 번호 = "어떤 드라이버인지"           → 적재할 때 커널이 빈 번호를 자동 배정
 *                                               (alloc_chrdev_region, 번호는 dmesg 로 확인)
 *   마이너 번호 = "그 드라이버의 몇 번째 장치인지" → 0 = 1P, 1 = 2P
 *   같은 종류의 엔코더 2개를 드라이버 하나로 처리하고, 마이너 번호로만 구분한다.
 *
 * [동작 방식 한눈에 보기]
 *
 *   커널 타이머(1ms마다)                         응용 프로그램
 *   ┌───────────────────────────┐              ┌──────────────────────┐
 *   │ GPLEV0 레지스터 읽기        │              │ read(/dev/rotary0)   │
 *   │ → 엔코더 방향 판정          │   delta 값   │ → 돌린 칸 수 받기      │
 *   │ → enc[i].delta 에 누적 ────┼────────────▶│ → 패들 이동           │
 *   └───────────────────────────┘  (읽으면 0)  └──────────────────────┘
 *
 * [과제 조건 관련]
 *   - gpiod, WiringPi, 커널 GPIO 드라이버를 쓰지 않는다.
 *     BCM2711(라즈베리 파이 4) GPIO 레지스터에 직접 읽고 쓴다.
 *   - 인터럽트(gpio_to_irq) 대신 타이머 폴링을 쓴다.
 *     인터럽트 연결은 커널 GPIO 드라이버를 거쳐야 해서 허용 여부가 애매하기 때문.
 *
 * [사용 예]
 *   sudo insmod rotary.ko              # 적재 → /dev/rotary0, rotary1 자동 생성
 *   sudo insmod rotary.ko invert=1     # 방향이 반대로 나올 때
 *   sudo insmod rotary.ko debounce_ms=30   # 한 번 눌렀는데 2번으로 셀 때
 *   sudo rmmod rotary                  # 제거
 * ============================================================================
 */
#include <linux/module.h>    /* module_init, MODULE_LICENSE 등 모듈 기본 */
#include <linux/kernel.h>    /* pr_info (커널 로그 출력) */
#include <linux/fs.h>        /* file_operations, alloc_chrdev_region */
#include <linux/cdev.h>      /* cdev (문자 장치) */
#include <linux/device.h>    /* class_create, device_create (/dev 자동 생성) */
#include <linux/io.h>        /* ioremap, ioread32, iowrite32 (레지스터 접근) */
#include <linux/hrtimer.h>   /* hrtimer (정밀 커널 타이머) */
#include <linux/ktime.h>     /* ktime_t (타이머 시간 단위) */
#include <linux/spinlock.h>  /* spinlock (동시 접근 보호) */
#include <linux/uaccess.h>   /* copy_to_user (커널 → 사용자 메모리 복사) */
#include <linux/version.h>   /* 커널 버전에 따라 함수 이름이 다른 부분 처리 */

#include "pong_dev.h"        /* 팀 공용 약속: struct rotary_data */

#define DEVICE_NAME "rotary"
#define NUM_ROTARY  2        /* 엔코더 개수 (1P, 2P) */


/* ============================================================================
 *  1. GPIO 레지스터 주소 (BCM2711 = 라즈베리 파이 4)
 * ============================================================================
 *  라즈베리 파이 3 는 0x3F200000 이므로 주소가 다르다. 우리 팀은 Pi 4 사용.
 *  레지스터는 GPIO_BASE 에서 얼마나 떨어져 있는지(오프셋)로 찾는다.
 */
#define GPIO_BASE        0xFE200000  /* GPIO 레지스터 시작 물리 주소 */
#define GPIO_SIZE        0xF4        /* ioremap 할 크기 (풀업 레지스터까지 포함) */

#define GPFSEL0          0x00  /* 기능 선택. 핀 하나당 3비트, 000 = 입력
                                * GPFSEL0 = GPIO 0~9, GPFSEL1 = 10~19, GPFSEL2 = 20~29 */
#define GPLEV0           0x34  /* 핀 현재 값. 비트 n = GPIO n 의 값 (0 또는 1)
                                * 한 번 읽으면 GPIO 0~31 을 동시에 알 수 있다 */
#define GPIO_PUP_PDN0    0xE4  /* 풀업/풀다운 설정 (Pi 4 전용). 핀 하나당 2비트
                                * 00 = 없음, 01 = 풀업, 10 = 풀다운
                                * REG0(0xE4) = GPIO 0~15, REG1(0xE8) = GPIO 16~31 */

/* 엔코더 핀 번호 (BCM 번호). 배열 인덱스 0 = 1P, 1 = 2P */
static const int clk_pin[NUM_ROTARY] = { 19, 16 };   /* CLK = A 신호 */
static const int dt_pin[NUM_ROTARY]  = { 26, 12 };   /* DT  = B 신호 */
static const int sw_pin[NUM_ROTARY]  = { 21, 20 };   /* SW  = 노브 누름 (풀업이라 평소 1, 누르면 0) */


/* ============================================================================
 *  2. 모듈 파라미터 — 코드를 고치지 않고 insmod 할 때 값을 바꿀 수 있다
 * ============================================================================
 *  예) sudo insmod rotary.ko invert=1 steps_per_detent=2
 *  0444 = 누구나 /sys/module/rotary/parameters/ 에서 읽기만 가능
 */

/* 엔코더를 "딸깍" 한 칸 돌릴 때 CLK·DT 상태가 몇 번 바뀌는지.
 * KY-040 모듈은 보통 4번 (00 → 10 → 11 → 01 → 00) 바뀐다.
 * 테스트에서 한 칸에 숫자가 2씩 바뀌거나 반 칸에 1씩 바뀌면 이 값을 조정한다. */
static int steps_per_detent = 4;
module_param(steps_per_detent, int, 0444);
MODULE_PARM_DESC(steps_per_detent, "딸깍 한 칸당 상태 변화 수 (기본 4)");

/* 배선(CLK·DT 를 바꿔 꽂음)이나 엔코더 모델에 따라 방향이 반대로 나올 수 있다.
 * 그럴 때 코드를 고치지 않고 invert=1 로 적재하면 +/- 가 뒤집힌다. */
static bool invert;
module_param(invert, bool, 0444);
MODULE_PARM_DESC(invert, "회전 방향 반전 (배선에 따라 반대로 나올 때 1)");

/* 몇 마이크로초마다 핀을 읽을지. 1000us = 1ms (요구사항 N-02).
 * 사람이 아무리 빨리 돌려도 1초에 수백 번 이하로 바뀌므로 1ms 면 충분하다. */
static int poll_us = 1000;
module_param(poll_us, int, 0444);
MODULE_PARM_DESC(poll_us, "폴링 주기 마이크로초 (기본 1000 = 1ms)");

/* 채터링 제거 시간. 스위치는 누르는 순간 접점이 수 ms 동안 붙었다 떨어졌다 한다.
 * 값이 이 시간 동안 계속 같아야 "진짜로 바뀌었다"고 인정한다. (중복 입력 방지) */
static int debounce_ms = 20;
module_param(debounce_ms, int, 0444);
MODULE_PARM_DESC(debounce_ms, "노브 누름 채터링 제거 시간 ms (기본 20)");

/* debounce_ms 를 타이머 몇 번 분량인지로 바꾼 값 (적재할 때 계산) */
static int sw_ticks;


/* ============================================================================
 *  3. 엔코더 상태 저장
 * ============================================================================ */
struct rotary {
	u8  prev;    /* 직전에 읽은 상태. 2비트 = (CLK << 1) | DT, 값 0~3 */
	int sub;     /* 한 칸(딸깍)이 완성되기 전까지 모인 상태 변화 수
	              * +4 가 되면 시계 방향 한 칸, -4 가 되면 반시계 방향 한 칸 */
	int delta;   /* 마지막 read() 이후 돌아간 칸 수 (+ 시계, - 반시계)
	              * read() 가 가져가면 0 으로 비운다 */

	/* 노브 누름(SW) */
	u8  sw_state;  /* 채터링을 거른 "확정된" 스위치 상태. 1 = 뗌, 0 = 누름 */
	int sw_cnt;    /* 지금 값이 sw_state 와 다른 상태로 몇 번 연속 읽혔는지 */
	int presses;   /* 마지막 read() 이후 누른 횟수. read() 가 가져가면 0 */
};

static struct rotary enc[NUM_ROTARY];   /* enc[0] = 1P, enc[1] = 2P */

/* 스핀락: 타이머 함수와 read() 가 enc[] 를 "동시에" 건드릴 수 있다.
 * 예) read() 가 delta 를 읽는 순간 타이머가 delta++ 를 하면 값이 꼬인다.
 * 그래서 enc[] 를 읽고 쓰는 동안에는 반드시 이 잠금을 잡는다.
 * (응용 프로그램의 pthread_mutex 와 같은 역할을 커널에서 하는 것) */
static DEFINE_SPINLOCK(enc_lock);

static void __iomem *gpio;          /* ioremap 으로 받은 GPIO 레지스터 가상 주소 */
static dev_t rotary_devt;           /* 커널이 배정해 준 장치 번호 (메이저 + 첫 마이너 0) */
static struct cdev rotary_cdev;     /* 커널에 등록할 문자 장치 */
static struct class *rotary_class;  /* /dev 파일 자동 생성용 */
static struct hrtimer poll_timer;   /* 1ms 마다 poll_fn() 을 부르는 타이머 */
static ktime_t poll_period;         /* 타이머 주기 */


/* ============================================================================
 *  4. 회전 방향 판정표 (쿼드러처 디코딩)
 * ============================================================================
 *  엔코더는 CLK(A)와 DT(B) 두 신호가 90도 어긋난 펄스를 낸다.
 *  두 신호를 묶어 2비트 상태(AB)로 보면, 돌리는 방향에 따라 바뀌는 순서가 다르다.
 *
 *    시계 방향   (CLK 가 먼저 바뀜) : 00 → 10 → 11 → 01 → 00 ...
 *    반시계 방향 (DT  가 먼저 바뀜) : 00 → 01 → 11 → 10 → 00 ...
 *
 *  그래서 "직전 상태"와 "현재 상태" 두 개만 보면 방향을 알 수 있다.
 *  인덱스 = (직전 상태 << 2) | 현재 상태  (0 ~ 15)
 *
 *    +1 : 시계 방향으로 한 단계
 *    -1 : 반시계 방향으로 한 단계
 *     0 : 안 바뀜, 또는 두 비트가 한꺼번에 바뀐 잘못된 변화
 *         (접점이 튀어서 생긴 노이즈 → 무시 = 채터링 제거 효과)
 *
 *  예) 직전 00(0), 현재 10(2) → 인덱스 0*4+2 = 2 → qdec[2] = +1 (시계 방향)
 */
static const s8 qdec[16] = {
	/* 현재:  00  01  10  11 */
	/* 직전 00 */  0, -1,  1,  0,
	/* 직전 01 */  1,  0,  0, -1,
	/* 직전 10 */ -1,  0,  0,  1,
	/* 직전 11 */  0,  1, -1,  0,
};


/* ============================================================================
 *  5. GPIO 레지스터 직접 제어 함수
 * ============================================================================ */

/* 핀을 입력으로 설정: GPFSELn 에서 해당 핀의 3비트를 000 으로 만든다.
 *   어느 레지스터? pin / 10  (예: GPIO23 → 2 → GPFSEL2)
 *   몇 번째 비트? (pin % 10) * 3  (예: GPIO23 → 3 * 3 = 9번 비트부터 3칸) */
static void gpio_set_input(int pin)
{
	u32 off = GPFSEL0 + (pin / 10) * 4;     /* 레지스터 하나가 4바이트 */
	u32 v = ioread32(gpio + off);           /* 현재 값을 읽고 */

	v &= ~(7u << ((pin % 10) * 3));         /* 해당 3비트만 0 으로 (다른 핀은 그대로) */
	iowrite32(v, gpio + off);               /* 다시 쓴다 */
}

/* 핀에 내부 풀업 켜기 (Pi 4 방식): 해당 핀의 2비트를 01 로 만든다.
 *   어느 레지스터? pin / 16  (예: GPIO23 → 1 → REG1)
 *   몇 번째 비트? (pin % 16) * 2  (예: GPIO23 → 7 * 2 = 14번 비트부터 2칸)
 * KY-040 모듈에는 외부 풀업이 이미 있지만, 모듈 없이 엔코더만 쓸 때를 대비해 켜 둔다. */
static void gpio_set_pullup(int pin)
{
	u32 off = GPIO_PUP_PDN0 + (pin / 16) * 4;
	u32 shift = (pin % 16) * 2;
	u32 v = ioread32(gpio + off);

	v &= ~(3u << shift);                    /* 해당 2비트를 00 으로 지우고 */
	v |=  (1u << shift);                    /* 01 (풀업) 으로 */
	iowrite32(v, gpio + off);
}

/* GPLEV0 값(lev)에서 i번째 엔코더의 상태 2비트를 뽑는다.
 *   결과 = (CLK 값 << 1) | DT 값  → 0(00), 1(01), 2(10), 3(11) */
static u8 read_ab(u32 lev, int i)
{
	return (((lev >> clk_pin[i]) & 1) << 1) | ((lev >> dt_pin[i]) & 1);
}


/* ============================================================================
 *  6. 타이머 함수 — 1ms 마다 커널이 자동으로 호출한다
 * ============================================================================
 *  응용 프로그램과 상관없이 계속 돌면서 회전을 세어 둔다.
 *  그래서 응용 프로그램이 잠깐 늦게 read() 해도 회전을 놓치지 않는다.
 */
static enum hrtimer_restart poll_fn(struct hrtimer *t)
{
	/* GPLEV0 을 "한 번만" 읽는다.
	 * → 1P·2P 의 CLK·DT 네 핀 값을 같은 순간에 얻어서 시간 차이가 없다. */
	u32 lev = ioread32(gpio + GPLEV0);
	unsigned long flags;
	int i;

	spin_lock_irqsave(&enc_lock, flags);    /* enc[] 보호 시작 */
	for (i = 0; i < NUM_ROTARY; i++) {
		struct rotary *e = &enc[i];
		u8 cur = read_ab(lev, i);       /* 현재 상태 */
		u8 sw  = (lev >> sw_pin[i]) & 1; /* 노브 누름: 1 = 뗌, 0 = 누름 */
		s8 step;

		/* --- 노브 누름: 채터링을 거르고 "누르는 순간"만 센다 ---
		 * 값이 sw_ticks 번(약 20ms) 연속 바뀐 채로 읽혀야 상태를 바꾼다.
		 * 1 → 0 으로 확정되는 순간 = 누름 1번. 누르고 있는 동안은 더 안 센다. */
		if (sw != e->sw_state) {
			if (++e->sw_cnt >= sw_ticks) {
				e->sw_state = sw;
				e->sw_cnt = 0;
				if (sw == 0)
					e->presses++;
			}
		} else {
			e->sw_cnt = 0;              /* 중간에 원래 값으로 돌아오면 튄 것 → 무시 */
		}

		/* --- 회전 --- */
		if (cur == e->prev)             /* 안 바뀌었으면 할 일 없음 */
			continue;

		/* 판정표로 방향 확인 (+1, -1, 0) */
		step = qdec[(e->prev << 2) | cur];
		e->prev = cur;
		if (invert)
			step = -step;

		/* 상태 변화를 모아서 4번(= 딸깍 한 칸)이 되면 한 칸으로 인정 */
		e->sub += step;
		if (e->sub >= steps_per_detent) {
			e->delta++;                     /* 시계 방향 한 칸 */
			e->sub -= steps_per_detent;
		} else if (e->sub <= -steps_per_detent) {
			e->delta--;                     /* 반시계 방향 한 칸 */
			e->sub += steps_per_detent;
		}
	}
	spin_unlock_irqrestore(&enc_lock, flags);  /* enc[] 보호 끝 */

	/* 다음 실행 시각을 1ms 뒤로 잡고 "계속 반복" 을 알린다 */
	hrtimer_forward_now(t, poll_period);
	return HRTIMER_RESTART;
}


/* ============================================================================
 *  7. 파일 연산 — 응용 프로그램이 open / read 할 때 불리는 함수
 * ============================================================================ */

/* open(): 어느 엔코더 파일을 열었는지 마이너 번호로 구분해서 기억해 둔다.
 *   /dev/rotary0 → 마이너 0 → 1P
 *   /dev/rotary1 → 마이너 1 → 2P */
static int rotary_open(struct inode *inode, struct file *file)
{
	int minor = iminor(inode);

	if (minor >= NUM_ROTARY)
		return -ENODEV;                 /* 없는 장치 */

	/* 이후 read() 에서 쓸 수 있도록 파일 구조체에 저장 */
	file->private_data = (void *)(long)minor;
	return 0;
}

/* read(): 마지막 read 이후 돌아간 칸 수를 넘겨주고 0 으로 비운다.
 *   기다리지 않고 바로 돌아온다 (안 돌렸으면 delta = 0).
 *   입력 스레드(app/input.c)가 1ms 마다 부르는 구조에 맞춘 것. */
static ssize_t rotary_read(struct file *file, char __user *buf,
			   size_t len, loff_t *off)
{
	int minor = (int)(long)file->private_data;
	struct rotary_data data;            /* pong_dev.h 에 정의된 전달 형식 */
	unsigned long flags;

	if (len < sizeof(data))
		return -EINVAL;                 /* 받을 공간이 너무 작음 */

	spin_lock_irqsave(&enc_lock, flags);
	data.delta = enc[minor].delta;      /* 모인 값을 꺼내고 */
	enc[minor].delta = 0;               /* 비운다 (다음 read 는 그 이후 값만) */
	data.pressed = enc[minor].presses;  /* 누른 횟수도 같은 방식 */
	enc[minor].presses = 0;
	spin_unlock_irqrestore(&enc_lock, flags);

	/* 커널 메모리 → 사용자 메모리 복사.
	 * 커널은 사용자 포인터(buf)에 직접 쓰면 안 되고 반드시 copy_to_user 를 쓴다. */
	if (copy_to_user(buf, &data, sizeof(data)))
		return -EFAULT;
	return sizeof(data);                /* 실제로 보낸 바이트 수 */
}

/* 이 드라이버가 지원하는 파일 연산 목록 (write 는 필요 없어서 없음) */
static const struct file_operations rotary_fops = {
	.owner = THIS_MODULE,
	.open  = rotary_open,
	.read  = rotary_read,
};


/* ============================================================================
 *  8. 적재 (insmod) — 순서가 중요하다
 * ============================================================================
 *  ① 레지스터 매핑 → ② 핀 설정 → ③ 장치 번호 등록 → ④ 문자 장치 등록
 *  → ⑤ /dev 파일 생성 → ⑥ 타이머 시작
 *  중간에 실패하면 goto 로 "이미 한 것만" 거꾸로 되돌린다.
 */
static int __init rotary_init(void)
{
	u32 lev;
	int i, ret;

	/* 잘못된 파라미터 방어 */
	if (steps_per_detent < 1)
		steps_per_detent = 1;
	if (poll_us < 100)
		poll_us = 100;                  /* 너무 짧으면 CPU 를 많이 씀 */
	if (debounce_ms < 0)
		debounce_ms = 0;
	sw_ticks = debounce_ms * 1000 / poll_us;   /* 20ms / 1ms = 20번 */
	if (sw_ticks < 1)
		sw_ticks = 1;

	/* ① GPIO 레지스터 물리 주소를 커널이 쓸 수 있는 가상 주소로 연결 */
	gpio = ioremap(GPIO_BASE, GPIO_SIZE);
	if (!gpio)
		return -ENOMEM;

	/* ② 엔코더 핀 6개(CLK·DT·SW × 2)를 입력 + 풀업으로 설정
	 *    SW 는 모듈에 풀업 저항이 없는 경우가 많아서 내부 풀업이 꼭 필요하다 */
	for (i = 0; i < NUM_ROTARY; i++) {
		gpio_set_input(clk_pin[i]);
		gpio_set_input(dt_pin[i]);
		gpio_set_input(sw_pin[i]);
		gpio_set_pullup(clk_pin[i]);
		gpio_set_pullup(dt_pin[i]);
		gpio_set_pullup(sw_pin[i]);
	}

	/* 시작 상태를 읽어 둔다 (첫 비교가 엉뚱하게 나오지 않도록) */
	lev = ioread32(gpio + GPLEV0);
	for (i = 0; i < NUM_ROTARY; i++) {
		enc[i].prev  = read_ab(lev, i);
		enc[i].sub   = 0;
		enc[i].delta = 0;
		enc[i].sw_state = (lev >> sw_pin[i]) & 1;   /* 지금 눌린 상태로 시작해도 누름으로 안 셈 */
		enc[i].sw_cnt   = 0;
		enc[i].presses  = 0;
	}

	/* ③ 마이너 0~1 (2개) 를 신청하고, 메이저 번호는 커널이 빈 번호로 골라 준다
	 *    → 다른 드라이버와 번호가 겹칠 일이 없다. 배정된 번호는 rotary_devt 에 담긴다 */
	ret = alloc_chrdev_region(&rotary_devt, 0, NUM_ROTARY, DEVICE_NAME);
	if (ret)
		goto err_unmap;

	/* ④ 문자 장치 등록: 이 번호로 open/read 하면 rotary_fops 의 함수가 불린다 */
	cdev_init(&rotary_cdev, &rotary_fops);
	ret = cdev_add(&rotary_cdev, rotary_devt, NUM_ROTARY);
	if (ret)
		goto err_region;

	/* ⑤ /dev/rotary0, /dev/rotary1 자동 생성 (직접 mknod 할 필요 없음)
	 *    커널 6.4 부터 class_create 인자가 하나로 바뀌어서 버전별로 나눔 */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
	rotary_class = class_create(DEVICE_NAME);
#else
	rotary_class = class_create(THIS_MODULE, DEVICE_NAME);
#endif
	if (IS_ERR(rotary_class)) {
		ret = PTR_ERR(rotary_class);
		goto err_cdev;
	}
	for (i = 0; i < NUM_ROTARY; i++)
		device_create(rotary_class, NULL, MKDEV(MAJOR(rotary_devt), i),
			      NULL, DEVICE_NAME "%d", i);   /* rotary0, rotary1 */

	/* ⑥ 1ms 타이머 시작
	 *    커널 6.13 부터 hrtimer_init 대신 hrtimer_setup 을 써서 버전별로 나눔 */
	poll_period = ns_to_ktime((u64)poll_us * 1000);   /* us → ns */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 13, 0)
	hrtimer_setup(&poll_timer, poll_fn, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
#else
	hrtimer_init(&poll_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	poll_timer.function = poll_fn;
#endif
	hrtimer_start(&poll_timer, poll_period, HRTIMER_MODE_REL);

	/* dmesg 로 확인할 수 있는 적재 메시지 */
	pr_info("rotary: loaded (major %d, minor 0-1, poll %dus, %d steps/detent, debounce %dms%s)\n",
		MAJOR(rotary_devt), poll_us, steps_per_detent, debounce_ms, invert ? ", inverted" : "");
	return 0;

	/* ---- 실패 시 되돌리기 (위에서 한 순서의 반대로) ---- */
err_cdev:
	cdev_del(&rotary_cdev);
err_region:
	unregister_chrdev_region(rotary_devt, NUM_ROTARY);
err_unmap:
	iounmap(gpio);
	return ret;
}


/* ============================================================================
 *  9. 제거 (rmmod) — 적재의 정확히 반대 순서로 정리한다
 * ============================================================================
 *  타이머를 가장 먼저 멈춰야 한다.
 *  (먼저 iounmap 하면 타이머가 사라진 주소를 읽다가 커널이 멈출 수 있음)
 */
static void __exit rotary_exit(void)
{
	int i;

	hrtimer_cancel(&poll_timer);                       /* ⑥ 타이머 정지 */
	for (i = 0; i < NUM_ROTARY; i++)                   /* ⑤ /dev 파일 삭제 */
		device_destroy(rotary_class, MKDEV(MAJOR(rotary_devt), i));
	class_destroy(rotary_class);
	cdev_del(&rotary_cdev);                            /* ④ 문자 장치 해제 */
	unregister_chrdev_region(rotary_devt, NUM_ROTARY); /* ③ 번호 반납 */
	iounmap(gpio);                                     /* ① 레지스터 매핑 해제 */
	pr_info("rotary: unloaded\n");
}

module_init(rotary_init);    /* insmod 할 때 rotary_init 실행 */
module_exit(rotary_exit);    /* rmmod 할 때 rotary_exit 실행 */

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Kim Junsik");
MODULE_DESCRIPTION("Pong Arena rotary encoder + push switch driver (BCM2711 register polling)");
