/*
 * rotary.c - 로터리 엔코더 2개(1P, 2P)의 회전량과 누름 횟수를 세는 드라이버 (담당: 김준식)
 *
 * /dev/rotary0 = 1P (CLK 19, DT 26, SW 21), /dev/rotary1 = 2P (CLK 16, DT 12, SW 20)
 * 1ms 타이머로 GPIO 레지스터를 직접 읽고, read() 하면 모인 값을 넘겨주고 0으로 비운다.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/io.h>
#include <linux/hrtimer.h>
#include <linux/ktime.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>

#include "pong_dev.h"

#define DEVICE_NAME "rotary"
#define NUM_ROTARY  2        /* 1P, 2P */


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
module_param(steps_per_detent, int, 0444);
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

static int sw_ticks;   /* debounce_ms 를 타이머 횟수로 바꾼 값 */


struct rotary {
	u8  prev;      /* 직전 상태 (CLK << 1 | DT) */
	int sub;       /* 한 칸이 되기 전까지 모인 상태 변화 */
	int delta;     /* 마지막 read 이후 돌린 칸 수 */
	u8  sw_state;  /* 채터링을 거른 스위치 상태 */
	int sw_cnt;    /* 다른 값이 연속으로 읽힌 횟수 */
	int presses;   /* 마지막 read 이후 누른 횟수 */
};

static struct rotary enc[NUM_ROTARY];

/* 타이머와 read 가 enc[] 를 동시에 건드리지 않게 막는다 */
static DEFINE_SPINLOCK(enc_lock);

static void __iomem *gpio;
static dev_t rotary_devt;   /* 커널이 배정해 준 장치 번호 */
static struct cdev rotary_cdev;
static struct class *rotary_class;
static struct hrtimer poll_timer;
static ktime_t poll_period;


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
	u32 off = GPFSEL0 + (pin / 10) * 4;
	u32 v = ioread32(gpio + off);

	v &= ~(7u << ((pin % 10) * 3));
	iowrite32(v, gpio + off);
}

/* 핀에 내부 풀업을 켠다 */
static void gpio_set_pullup(int pin)
{
	u32 off = GPIO_PUP_PDN0 + (pin / 16) * 4;
	u32 shift = (pin % 16) * 2;
	u32 v = ioread32(gpio + off);

	v &= ~(3u << shift);
	v |=  (1u << shift);
	iowrite32(v, gpio + off);
}

/* i번째 엔코더의 CLK, DT 값을 2비트로 묶는다 */
static u8 read_ab(u32 lev, int i)
{
	int clk = (lev >> clk_pin[i]) & 1;
	int dt  = (lev >> dt_pin[i]) & 1;

	return clk * 2 + dt;
}


/* 1ms 마다 불려서 회전과 누름을 센다 */
static enum hrtimer_restart poll_fn(struct hrtimer *t)
{
	u32 lev = ioread32(gpio + GPLEV0);   /* 모든 핀을 한 번에 읽는다 */
	unsigned long flags;
	int i;

	spin_lock_irqsave(&enc_lock, flags);
	for (i = 0; i < NUM_ROTARY; i++) {
		struct rotary *e = &enc[i];
		u8 cur = read_ab(lev, i);
		u8 sw  = (lev >> sw_pin[i]) & 1;
		s8 step;

		/* 누름: 값이 sw_ticks 번 연속 바뀌어야 인정하고, 1 -> 0 일 때만 센다 */
		if (sw != e->sw_state) {
			e->sw_cnt++;
			if (e->sw_cnt >= sw_ticks) {
				e->sw_state = sw;
				e->sw_cnt = 0;
				if (sw == 0)
					e->presses++;
			}
		} else {
			e->sw_cnt = 0;
		}

		/* 회전 */
		if (cur == e->prev)
			continue;

		step = qdec[e->prev * 4 + cur];
		e->prev = cur;
		if (invert)
			step = -step;

		/* 상태 변화가 steps_per_detent 번 모이면 한 칸 */
		e->sub += step;
		if (e->sub >= steps_per_detent) {
			e->delta++;
			e->sub -= steps_per_detent;
		} else if (e->sub <= -steps_per_detent) {
			e->delta--;
			e->sub += steps_per_detent;
		}
	}
	spin_unlock_irqrestore(&enc_lock, flags);

	hrtimer_forward_now(t, poll_period);
	return HRTIMER_RESTART;
}


/* 마이너 번호로 1P, 2P 를 구분해 저장한다 */
static int rotary_open(struct inode *inode, struct file *file)
{
	int minor = iminor(inode);

	if (minor >= NUM_ROTARY)
		return -ENODEV;

	file->private_data = (void *)(long)minor;
	return 0;
}

/* 모인 회전량과 누름 횟수를 넘겨주고 0으로 비운다 */
static ssize_t rotary_read(struct file *file, char __user *buf,
			   size_t len, loff_t *off)
{
	int minor = (int)(long)file->private_data;
	struct rotary_data data;
	unsigned long flags;

	if (len < sizeof(data))
		return -EINVAL;

	spin_lock_irqsave(&enc_lock, flags);
	data.delta = enc[minor].delta;
	enc[minor].delta = 0;
	data.pressed = enc[minor].presses;
	enc[minor].presses = 0;
	spin_unlock_irqrestore(&enc_lock, flags);

	if (copy_to_user(buf, &data, sizeof(data)))
		return -EFAULT;
	return sizeof(data);
}

static const struct file_operations rotary_fops = {
	.owner = THIS_MODULE,
	.open  = rotary_open,
	.read  = rotary_read,
};


static int __init rotary_init(void)
{
	u32 lev;
	int i, ret;

	if (steps_per_detent < 1)
		steps_per_detent = 1;
	if (poll_us < 100)
		poll_us = 100;
	if (debounce_ms < 0)
		debounce_ms = 0;
	sw_ticks = debounce_ms * 1000 / poll_us;
	if (sw_ticks < 1)
		sw_ticks = 1;

	gpio = ioremap(GPIO_BASE, GPIO_SIZE);
	if (!gpio)
		return -ENOMEM;

	/* 핀 6개를 입력 + 풀업으로 설정한다 */
	for (i = 0; i < NUM_ROTARY; i++) {
		gpio_set_input(clk_pin[i]);
		gpio_set_input(dt_pin[i]);
		gpio_set_input(sw_pin[i]);
		gpio_set_pullup(clk_pin[i]);
		gpio_set_pullup(dt_pin[i]);
		gpio_set_pullup(sw_pin[i]);
	}

	/* 시작 상태를 읽어 둔다 */
	lev = ioread32(gpio + GPLEV0);
	for (i = 0; i < NUM_ROTARY; i++) {
		enc[i].prev  = read_ab(lev, i);
		enc[i].sub   = 0;
		enc[i].delta = 0;
		enc[i].sw_state = (lev >> sw_pin[i]) & 1;
		enc[i].sw_cnt   = 0;
		enc[i].presses  = 0;
	}

	/* 메이저 번호는 커널에게 자동으로 배정받는다 (마이너 0~1) */
	ret = alloc_chrdev_region(&rotary_devt, 0, NUM_ROTARY, DEVICE_NAME);
	if (ret)
		goto err_unmap;

	cdev_init(&rotary_cdev, &rotary_fops);
	ret = cdev_add(&rotary_cdev, rotary_devt, NUM_ROTARY);
	if (ret)
		goto err_region;

	rotary_class = class_create(DEVICE_NAME);
	if (IS_ERR(rotary_class)) {
		ret = PTR_ERR(rotary_class);
		goto err_cdev;
	}
	for (i = 0; i < NUM_ROTARY; i++)
		device_create(rotary_class, NULL, MKDEV(MAJOR(rotary_devt), i),
			      NULL, DEVICE_NAME "%d", i);

	poll_period = ns_to_ktime((u64)poll_us * 1000);
	hrtimer_setup(&poll_timer, poll_fn, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	hrtimer_start(&poll_timer, poll_period, HRTIMER_MODE_REL);

	pr_info("rotary: loaded (major %d, minor 0-1, poll %dus, %d steps/detent, debounce %dms%s)\n",
		MAJOR(rotary_devt), poll_us, steps_per_detent, debounce_ms, invert ? ", inverted" : "");
	return 0;

err_cdev:
	cdev_del(&rotary_cdev);
err_region:
	unregister_chrdev_region(rotary_devt, NUM_ROTARY);
err_unmap:
	iounmap(gpio);
	return ret;
}

/* 타이머를 먼저 멈추고, 적재의 반대 순서로 정리한다 */
static void __exit rotary_exit(void)
{
	int i;

	hrtimer_cancel(&poll_timer);
	for (i = 0; i < NUM_ROTARY; i++)
		device_destroy(rotary_class, MKDEV(MAJOR(rotary_devt), i));
	class_destroy(rotary_class);
	cdev_del(&rotary_cdev);
	unregister_chrdev_region(rotary_devt, NUM_ROTARY);
	iounmap(gpio);
	pr_info("rotary: unloaded\n");
}

module_init(rotary_init);
module_exit(rotary_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Kim Junsik");
MODULE_DESCRIPTION("Pong Arena rotary encoder + push switch driver (BCM2711 register polling)");
