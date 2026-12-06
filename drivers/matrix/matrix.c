/*
 * matrix.c — 8x8 도트 매트릭스 6개(3x2 배치, 24x16칸) 드라이버 (담당: 김유현)
 * 요구사항 F-04, N-05
 *
 * 하는 일
 *   - 응용 프로그램이 /dev/matrix 에 write() 한 48바이트 비트맵을 프레임 버퍼에 저장함
 *   - 커널 고해상도 타이머(hrtimer)가 0.5ms 마다 한 열씩 켜는 "열 스캔"을 함
 *     (한 번에 한 열만 켜지만 빠르게 돌려서 사람 눈에는 전체가 켜진 것처럼 보임)
 *   - 비트 순서는 include/pong_dev.h 의 약속을 따름
 *
 * 회로 (788BS 6개 + 74HC595 5개 데이지 체인 + ULN2803 3개)
 *
 *   GPIO23(DS) ─▶ U1 ─▶ U2 ─▶ U3 ─▶ U4 ─▶ U5     (앞 칩의 Q7' → 다음 칩의 DS)
 *                 │     │     │     │     │
 *               행0~7 행8~15 열16~23 열8~15 열0~7
 *              (220Ω 저항 경유)  (ULN A, B, C 경유)
 *
 *   - GPIO24(SH_CP), GPIO25(ST_CP)는 5개 칩에 모두 연결함
 *   - 595 의 MR(10번)은 5V, OE(13번)는 GND 에 고정함
 *   - 788BS 는 공통 애노드라서 행 핀이 LED 의 +(애노드), 열 핀이 -(캐소드)임
 *   - 행: 595(U1, U2) 출력 HIGH → 저항을 지나 LED 에 전류가 흐름 → 그 칸이 켜짐
 *   - 열: 595(U3~U5) 출력 HIGH → ULN2803 이 그 열을 GND 로 끌어당김 → 열 선택
 *     (ULN2803 은 595 출력만으로는 감당 못 하는 열 전류(최대 16칸분)를 대신 흘려 주는 칩)
 *   - 저항이 행 쪽에 있어서 열을 하나씩 켜는 "열 스캔"을 함
 *     (행 스캔을 하면 저항 하나로 최대 24칸이 나눠 써서 켜진 칸 수에 따라 밝기가 달라짐)
 *   - 칩 하나의 출력 Q0(QA)~Q7(QH)은 번호가 작은 행/열부터 차례로 연결함
 *     (예: U1 의 Q0 → R1 → 1행(9번 핀), U5 의 Q0 → ULN C OUT1 → M3·M6 의 1열(13번 핀))
 *   - 보드 C 의 M1~M3 은 행 핀끼리 묶어 U1, 보드 D 의 M4~M6 은 행 핀끼리 묶어 U2 에 연결하고,
 *     ULN A 는 M1·M4, ULN B 는 M2·M5, ULN C 는 M3·M6 의 열 핀에 연결함
 *   - 매트릭스는 글자 면이 오른쪽(보드 D 쪽)이 되게 꽂혀 있음. 글자 면이 아래로 보이게
 *     보면 보드 C 가 위쪽(행 0~7), M3·M6 이 왼쪽(열 0~7), M1·M4 가 오른쪽(열 16~23)이 됨
 *     → 열 칩은 U5 가 열 0~7, U4 가 열 8~15, U3 이 열 16~23 을 맡음
 *
 *   Covers GPIO pin 23(DS), 24(SH), 25(ST)
 */
#include <linux/atomic.h>
#include <linux/cdev.h> //character device 관련
#include <linux/delay.h> //sleep()과 같은 함수
#include <linux/device.h> //device create() 함수 제공
#include <linux/init.h> //커널모듈과 관련된 함수
#include <linux/kernel.h> //커널 표준함수를 위한 헤더파일
#include <linux/module.h> //모듈을 위한 매크로 함수 위한 헤더
#include <linux/printk.h> //커널 로그 버퍼에 문자열 기록 함수 제공
#include <linux/types.h> //커널 기본 데이터 타임 지원
#include <linux/uaccess.h> //유저스페이스에서
#include <asm/uaccess.h>
#include <asm/errno.h>
#include <asm/io.h>

/* 행 스캔 타이머와 프레임 버퍼 잠금에 필요한 헤더를 추가했음 */
#include <linux/hrtimer.h> //고해상도 타이머(hrtimer)
#include <linux/ktime.h> //타이머 시간 단위(ktime_t)
#include <linux/spinlock.h> //타이머 콜백과 write()가 함께 쓰는 버퍼 보호
#include <linux/string.h> //memset(), memcpy()

#include "../../include/pong_dev.h" //MATRIX_BYTES, MATRIX_CLEAR 등 팀 공용 약속 (이 파일 위치 기준 상대 경로)

#define DEVICE_NAME "matrix"
#define GPIO_BASE_ADDR 0xFE200000

/* 매트릭스 1개로 먼저 테스트할 때는 single/matrix_single.c 를 씀 */

#define SCAN_COLS MATRIX_COLS          //스캔할 열 수 = 24
#define ROW_CHIPS (MATRIX_ROWS / 8)    //행을 맡는 595 개수 = 2 (체인 앞쪽 U1, U2)
#define COL_CHIPS (MATRIX_COLS / 8)    //열을 맡는 595 개수 = 3 (행 칩 뒤쪽 U3~U5, 체인 끝 U5 가 열 0~7)
#define NUM_CHIPS (ROW_CHIPS + COL_CHIPS)

/*
 * 한 열을 켜 두는 시간(마이크로초).
 * 24열 x 0.5ms = 12ms 마다 화면 전체를 한 번 그림 → 초당 약 83번 갱신.
 * 값을 키우면 깜빡임이 보이고, 너무 줄이면 CPU 를 많이 씀.
 */
#define COL_PERIOD_US 500

static int major;
static struct class *cls;

/*Covers GPIO pin 23(DS), 24(SH), 25(ST)*/
static volatile uint32_t *gpfsel2;
static volatile uint32_t *gpset0;
static volatile uint32_t *gpclr0;

/*
 * 프레임 버퍼: 지금 화면에 보여 줄 48바이트 비트맵.
 * write()가 채우고, 타이머 콜백이 한 열(16칸)씩 꺼내서 595 로 보냄.
 * 타이머 콜백은 인터럽트 문맥이라 잠들 수 없어서 mutex 대신 spinlock 으로 보호함.
 */
static uint8_t fb[MATRIX_BYTES];
static DEFINE_SPINLOCK(fb_lock);

static struct hrtimer scan_timer; //열 스캔 타이머
static int cur_col;               //다음에 켤 열 번호 (타이머 콜백에서만 씀)

/*Prototypes*/
static int matrix_open(struct inode *, struct file *);
static int matrix_release(struct inode *, struct file *);
static ssize_t matrix_write(struct file *, const char __user *, size_t, loff_t *);
static long matrix_ioctl(struct file*, unsigned int, unsigned long);

static struct file_operations matrix_fops = {
    .open = matrix_open,
    .release = matrix_release,
    .write = matrix_write,
    .unlocked_ioctl = matrix_ioctl,
};

/* ioctl 매직 넘버와 명령(MATRIX_MAGIC, MATRIX_CLEAR)은 응용과 같이 쓰도록 pong_dev.h 에 두었음 */

static int matrix_open(struct inode *inode, struct file *file)
{
    pr_info("Device driver %s is opened.\n", DEVICE_NAME);

    return 0;
}

static int matrix_release(struct inode *inode, struct file *file)
{
    pr_info("Device driver %s is close.\n", DEVICE_NAME);

    return 0;
}

static inline void __write_1bit(uint8_t b, int gpio_pin)
{
    *gpset0 = (0x1 & b) << gpio_pin;
    *gpclr0 = (0x1 & !b) << gpio_pin;
}

/*
 * 595 칩 하나 분량(8비트)을 밀어 넣는 코드.
 * qbits 의 bit n 이 칩의 Qn 출력으로 가도록 Q7 → Q0 순서로 보냄.
 * (먼저 보낸 비트일수록 멀리 밀려가서, 8번 밀면 처음 보낸 비트가 Q7 에 자리 잡음)
 */
static inline void __shift_byte(uint8_t qbits)
{
    int i;

    for(i=7; i>=0; i--){
        __write_1bit((qbits >> i) & 0x1, 23); //DS(23): 이번에 보낼 비트

        *gpset0 = (0x1 << 24);   //SH(24) 펄스: 1비트 시프트
        udelay(1);
        *gpclr0 = (0x1 << 24);
    }
}

/*
 * 체인 전체(칩 NUM_CHIPS 개)에 값을 보내고 한 번에 출력하는 코드.
 * chip[0] 은 DS 에 가장 가까운 칩(U1), chip[NUM_CHIPS-1] 은 가장 먼 칩임.
 * 먼저 보낸 값이 가장 멀리 가므로 가장 먼 칩의 값부터 보냄.
 * ST 펄스는 실습 코드처럼 매 비트마다 주지 않고 전부 보낸 뒤 한 번만 줌
 * (그래야 밀어 넣는 도중의 모습이 화면에 비치지 않음).
 */
static void __send_chain(const uint8_t *chip)
{
    int i;

    for(i=NUM_CHIPS-1; i>=0; i--){
        __shift_byte(chip[i]);
    }

    *gpset0 = (0x1 << 25);   //ST(25) 펄스: 595 출력에 한꺼번에 반영(래치)
    udelay(1);
    *gpclr0 = (0x1 << 25);
}

/* 모든 595 출력을 0 으로 만들어 매트릭스를 완전히 끄는 코드 */
static void __all_off(void)
{
    uint8_t chip[NUM_CHIPS];

    memset(chip, 0, sizeof(chip));
    __send_chain(chip);
}

/*
 * 열 스캔 타이머 콜백: COL_PERIOD_US 마다 커널이 자동으로 부르는 함수.
 * 부를 때마다 열 하나만 켜고, 다음 번에는 그다음 열을 켬 (0 → 1 → ... → 23 → 0 ...).
 */
static enum hrtimer_restart matrix_timer_cb(struct hrtimer *timer)
{
    uint8_t chip[NUM_CHIPS];
    uint8_t mask = 0x80 >> (cur_col % 8); //이번 열이 각 행 바이트에서 차지하는 비트 (MSB = 왼쪽)
    int r;

    memset(chip, 0, sizeof(chip));

    /* 행 칩: 이번 열의 16칸을 행 순서대로 넣음 (행 r → U1/U2 의 Q(r%8)), 잠금 안에서 읽고 바로 풂 */
    spin_lock(&fb_lock);
    for(r=0; r<MATRIX_ROWS; r++){
        if(fb[r * MATRIX_ROW_BYTES + cur_col / 8] & mask)
            chip[r / 8] |= (0x1 << (r % 8));
    }
    spin_unlock(&fb_lock);

    /* 열 칩: 이번 열에 해당하는 출력 하나만 HIGH (예: 열 1 → U5 의 Q1 → ULN C, 열 17 → U3 의 Q1 → ULN A) */
    chip[NUM_CHIPS - 1 - cur_col / 8] = (0x1 << (cur_col % 8));

    __send_chain(chip);

    cur_col = (cur_col + 1) % SCAN_COLS;

    /* 지금 시각 기준으로 COL_PERIOD_US 뒤에 다시 불리도록 예약함 */
    hrtimer_forward_now(timer, ns_to_ktime((u64)COL_PERIOD_US * 1000));
    return HRTIMER_RESTART;
}

/*
 * 응용 프로그램이 보낸 비트맵(최대 48바이트)을 프레임 버퍼에 넣는 코드.
 * 48바이트보다 적게 오면 나머지는 0(꺼짐)으로 채움. 실제 화면 출력은 타이머가 함.
 */
static ssize_t matrix_write(struct file *filp, const char __user *buff, size_t len, loff_t *off)
{
    uint8_t ksbuf[MATRIX_BYTES];
    size_t len_to_copy;
    unsigned long flags;
    int res;

    memset(ksbuf, 0, sizeof(ksbuf));
    len_to_copy = min(sizeof(ksbuf), len);
    res = copy_from_user(ksbuf, buff, len_to_copy);
    if(res > 0){
        pr_alert("Copy from user failed \n");
        return -EFAULT;
    }

    /* 타이머 콜백이 반쯤 바뀐 화면을 읽지 않도록 잠그고 한 번에 바꿈 */
    spin_lock_irqsave(&fb_lock, flags);
    memcpy(fb, ksbuf, MATRIX_BYTES);
    spin_unlock_irqrestore(&fb_lock, flags);

    return len_to_copy;
}

static long matrix_ioctl(struct file* filp, unsigned int cmd, unsigned long data)
{
    unsigned long flags;

    switch(cmd){
    case MATRIX_CLEAR:
        /* 프레임 버퍼를 0 으로 비우는 코드 → 다음 스캔부터 화면이 꺼짐 */
        spin_lock_irqsave(&fb_lock, flags);
        memset(fb, 0, sizeof(fb));
        spin_unlock_irqrestore(&fb_lock, flags);
        break;
    default:
        return -EINVAL;
    }

    return 0;
}

static int __init matrix_init(void)
{
    struct device *dev;
    int ret;

    /*
     * 메이저 번호를 커널에게 자동으로 배정받는 코드 (0 을 넘기면 비어 있는 번호를 골라 돌려줌).
     * 처음에는 pong_dev.h 의 240 으로 고정했는데, 커널이 다른 드라이버에 자동 배정할 때도
     * 234~254 를 써서 이미 누가 240 을 쓰고 있으면 insmod 가 "Device or resource busy" 로 실패했음.
     * /dev/matrix 파일은 device_create 가 배정된 번호로 만들어 주고, 응용은 이름으로 열기 때문에
     * 번호가 바뀌어도 상관없음.
     */
    major = register_chrdev(0, DEVICE_NAME, &matrix_fops);
    if(major < 0 ){
        pr_info("Registering matrix device failed with %d.\n", major);
        return major;
    }

    pr_info("This device was assigned major number %d. \n", major);

    cls = class_create(DEVICE_NAME);

    dev = device_create(cls, NULL, MKDEV(major, 0), NULL, DEVICE_NAME);

    pr_info("Device created on /dev/%s \n", DEVICE_NAME);

    /*GPIO address mapping*/
    gpfsel2 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x08, 4);
    gpset0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x1C, 4);
    gpclr0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x28, 4);


    /* FSEL 23: 출력(001) — GPIO23 → GPFSEL2, shift = 3*3 = 9 */
    *gpfsel2 = (*gpfsel2 & ~(0x7 << 9)) | (0x1 << 9);
    /* FSEL 24: 출력(001) — GPIO24 → GPFSEL2, shift = 4*3 = 12 */
    *gpfsel2 = (*gpfsel2 & ~(0x7 << 12)) | (0x1 << 12);
    /* FSEL 25: 출력(001) — GPIO25 → GPFSEL2, shift = 5*3 = 15 */
    *gpfsel2 = (*gpfsel2 & ~(0x7 << 15)) | (0x1 << 15);

    /* 초기 상태: 세 핀 모두 LOW, 595 출력도 전부 꺼서 켜질 때 쓰레기 값이 안 보이게 함 */
    *gpclr0 = (0x1 << 23) | (0x1 << 24) | (0x1 << 25);
    memset(fb, 0, sizeof(fb));
    __all_off();

    /* 열 스캔 타이머를 만들고 시작하는 코드 (커널 6.18 기준) */
    cur_col = 0;
    hrtimer_setup(&scan_timer, matrix_timer_cb, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
    hrtimer_start(&scan_timer, ns_to_ktime((u64)COL_PERIOD_US * 1000), HRTIMER_MODE_REL);

    pr_info("Matrix column scan started (%d cols, %d us per col)\n", SCAN_COLS, COL_PERIOD_US);

    return 0;

}

static void __exit matrix_exit(void)
{
    /* 타이머를 먼저 멈춰야 함 (멈추기 전에 레지스터를 풀면 콜백이 해제된 주소에 씀) */
    hrtimer_cancel(&scan_timer);

    /* 마지막으로 켜져 있던 열이 계속 켜져 있지 않도록 전부 끔 */
    __all_off();

    device_destroy(cls, MKDEV(major, 0));
    class_destroy(cls);
    unregister_chrdev(major, DEVICE_NAME);

    iounmap(gpfsel2);
    iounmap(gpset0);
    iounmap(gpclr0);
}

module_init(matrix_init);
module_exit(matrix_exit);

MODULE_LICENSE("GPL");
