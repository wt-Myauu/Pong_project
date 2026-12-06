/*
 * buzzer.c — 액티브 부저 드라이버
 * 요구사항 F-02, F-05, F-17
 *
 * 하는 일
 *   - ioctl(BUZZER_ON) 이면 부저를 켜고, ioctl(BUZZER_OFF) 이면 끔
 *   - write() 로 1바이트를 보내도 됨 (0 = 끔, 0 이 아니면 켬)
 *   - 액티브 부저라서 핀을 HIGH 로 두기만 하면 정해진 음이 남 (음 높이는 못 바꿈)
 *     효과음은 응용(사운드 스레드)이 켜고 끄는 길이·횟수로 구분함
 *   - 응용이 켠 채로 죽어도 계속 울리지 않도록 release(close) 때 끔
 *
 * 회로 (보드 A 배선도, reference file/GPIO 맵.png)
 *   GPIO9 ─▶ 1kΩ ─▶ NPN 트랜지스터(S8050) B
 *                   C ─▶ 부저 -다리,  부저 +다리 ─▶ 5V
 *                   E ─▶ GND
 *   → GPIO9 HIGH = 트랜지스터 ON = 부저 울림
 *
 *   - GPIO9 는 SPI MISO 핀이라 SPI 를 켜 두면 안 됨 (기본값은 꺼짐)
 *
 *   Covers GPIO pin 9(BUZZER)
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
//#include <linux/version.h> //커널에 버전정보 저장
#include <asm/uaccess.h>
#include <asm/errno.h>
#include <asm/io.h>

#include "../../include/pong_dev.h" //BUZZER_ON, BUZZER_OFF 등 팀 공용 약속 (이 파일 위치 기준 상대 경로)

#define DEVICE_NAME "buzzer"
#define GPIO_BASE_ADDR 0xFE200000

static int major;
static struct class *cls;

/*Covers GPIO pin 9(BUZZER)*/
static volatile uint32_t *gpfsel0;
static volatile uint32_t *gpset0;
static volatile uint32_t *gpclr0;

/*Prototypes*/
static int buzzer_open(struct inode *, struct file *);
static int buzzer_release(struct inode *, struct file *);
static ssize_t buzzer_write(struct file *, const char __user *, size_t, loff_t *);
static long buzzer_ioctl(struct file*, unsigned int, unsigned long);

static struct file_operations buzzer_fops = {
    .open = buzzer_open,
    .release = buzzer_release,
    .write = buzzer_write,
    .unlocked_ioctl = buzzer_ioctl,
};

/* ioctl 매직 넘버와 명령(BUZZER_MAGIC, BUZZER_ON, BUZZER_OFF)은 응용과 같이 쓰도록 pong_dev.h 에 두었음 */

static int buzzer_open(struct inode *inode, struct file *file)
{
    pr_info("Device driver %s is opened.\n", DEVICE_NAME);

    return 0;
}

static int buzzer_release(struct inode *inode, struct file *file)
{
    *gpclr0 = (0x1 << 9); //켜 둔 채로 닫혀도 소리가 남지 않게 끔

    pr_info("Device driver %s is close.\n", DEVICE_NAME);

    return 0;
}

/*
 * GPSET0/GPCLR0 쓰기는 레지스터 한 번 쓰기라서 여러 프로세스가 동시에 불러도
 * 섞일 중간 상태가 없음 → 이 드라이버는 mutex 가 필요 없음
 */
static inline void __write_1bit(uint8_t b, int gpio_pin)
{
    *gpset0 = (0x1 & b) << gpio_pin;
    *gpclr0 = (0x1 & !b) << gpio_pin;
}

static ssize_t buzzer_write(struct file *filp, const char __user *buff, size_t len, loff_t *off)
{
    uint8_t byteval;

    if(len == 0){
        return 0;
    }

    if(get_user(byteval, buff) != 0){
        pr_alert("Copy from user failed \n");
        return -EFAULT;
    }

    __write_1bit(byteval != 0, 9); //BUZZER(9): 0 이 아니면 켬

    return len;
}

static long buzzer_ioctl(struct file* filp, unsigned int cmd, unsigned long data)
{
    switch(cmd){
    case BUZZER_ON:
        *gpset0 = (0x1 << 9); //BUZZER(9): HIGH → 울림
        break;
    case BUZZER_OFF:
        *gpclr0 = (0x1 << 9); //BUZZER(9): LOW → 멈춤
        break;
    default:
        return -EINVAL;
    }

    return 0;
}

static int __init buzzer_init(void)
{
    struct device *dev;
    int ret;

    major = register_chrdev(0, DEVICE_NAME, &buzzer_fops);
    if(major < 0 ){
        pr_err("Registering buzzer device failed with %d.\n", major);
        return major;
    }

    pr_info("This device was assigned major number %d. \n", major);

    cls = class_create(DEVICE_NAME);
    if(IS_ERR(cls)){
        ret = PTR_ERR(cls);
        pr_err("class_create failed with %d.\n", ret);
        goto err_class;
    }

    dev = device_create(cls, NULL, MKDEV(major, 0), NULL, DEVICE_NAME);
    if(IS_ERR(dev)){
        ret = PTR_ERR(dev);
        pr_err("device_create failed with %d.\n", ret);
        goto err_device;
    }

    pr_info("Device created on /dev/%s \n", DEVICE_NAME);

    /*GPIO address mapping*/
    gpfsel0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x00, 4);
    gpset0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x1C, 4);
    gpclr0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x28, 4);
    if(!gpfsel0 || !gpset0 || !gpclr0){
        pr_err("ioremap failed.\n");
        ret = -ENOMEM;
        goto err_ioremap;
    }

    /* 초기 상태: 출력으로 바꾸기 전에 먼저 LOW 로 정해 둬서 적재 순간 삑 소리가 나지 않게 함 */
    *gpclr0 = (0x1 << 9);

    /* FSEL 9: 출력(001) — GPIO9 → GPFSEL0, shift = 9*3 = 27 */
    *gpfsel0 = (*gpfsel0 & ~(0x7 << 27)) | (0x1 << 27);

    return 0;

err_ioremap:
    if(gpfsel0) iounmap(gpfsel0);
    if(gpset0) iounmap(gpset0);
    if(gpclr0) iounmap(gpclr0);
    device_destroy(cls, MKDEV(major, 0));
err_device:
    class_destroy(cls);
err_class:
    unregister_chrdev(major, DEVICE_NAME);
    return ret;
}

static void __exit buzzer_exit(void)
{
    *gpclr0 = (0x1 << 9); //모듈을 내릴 때 소리가 남아 있지 않도록 끔

    device_destroy(cls, MKDEV(major, 0));
    class_destroy(cls);
    unregister_chrdev(major, DEVICE_NAME);

    iounmap(gpfsel0);
    iounmap(gpset0);
    iounmap(gpclr0);
}

module_init(buzzer_init);
module_exit(buzzer_exit);

MODULE_LICENSE("GPL");
