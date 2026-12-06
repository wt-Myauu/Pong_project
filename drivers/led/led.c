#include <linux/atomic.h>
#include <linux/cdev.h>    //character device 관련
#include <linux/delay.h>   //sleep()과 같은 함수
#include <linux/device.h>  //device create() 함수 제공
#include <linux/init.h>    //커널모듈과 관련된 함수
#include <linux/kernel.h>  //커널 표준함수를 위한 헤더파일
#include <linux/module.h>  //모듈을 위한 매크로 함수 위한 헤더
#include <linux/printk.h>  //커널 로그 버퍼에 문자열 기록 함수 제공
#include <linux/types.h>   //커널 기본 데이터 타임 지원
#include <linux/uaccess.h> //유저스페이스에서
//#include <linux/version.h> //커널에 버전정보 저장
#include <asm/uaccess.h>
#include <asm/errno.h>
#include <asm/io.h>

#define DEVICE_NAME "led"
#define GPIO_BASE_ADDR 0xFE200000


static int major;
static struct class *cls;

/*Covers GPIO pin 1P: 4(b0) 17(b1) 27(b2) 22(b3) 10(b4)
2P: 14(b5) 15(b6) 18(b7) 8(b8) 7(b9)*/
static volatile uint32_t *gpfsel0;
static volatile uint32_t *gpfsel1;
static volatile uint32_t *gpfsel2;
static volatile uint32_t *gpset0;
static volatile uint32_t *gpclr0;

/*Prototypes*/
static int led_open(struct inode *, struct file *);
static int led_release(struct inode *, struct file *);
static ssize_t led_write(struct file *, const char __user *, size_t, loff_t *);

static struct file_operations led_fops = {
    .open = led_open,
    .release = led_release,
    .write = led_write,
};

static int led_open(struct inode *inode, struct file *file)
{
    pr_info("Device driver %s is opened.\n", DEVICE_NAME);

    return 0;
}

static int led_release(struct inode *inode, struct file *file)
{
     pr_info("Device driver %s is close.\n", DEVICE_NAME);

    return 0;
}

static inline void __write_1bit(uint8_t b, int gpio_pin)
{
    *gpset0 = (0x1 & b) << gpio_pin;
    *gpclr0 = (0x1 & !b) << gpio_pin;
}

static ssize_t led_write(struct file *filp, const char __user *buff, size_t len, loff_t *off)
{
    int len_to_copy, res;
    uint8_t ksbuf[2];
    uint16_t val;

    // 1바이트만 오면 b8, b9 는 0(꺼짐)
    memset(ksbuf, 0, sizeof(ksbuf));
    len_to_copy = min(sizeof(ksbuf), len);
    res = copy_from_user(ksbuf, buff, len_to_copy);
    if(res > 0){
        pr_alert("Copy from user failed \n");
        return -EFAULT;
    }

    // ksbuf[0] = b7~b0, ksbuf[1] = b9~b8 (uint16_t 를 그대로 write 하면 됨)
    val = ksbuf[0] | (ksbuf[1] << 8);

    pr_info("User input: 0x%X\n", val);

    //1P LED
    __write_1bit(0x1 & val, 4);
    __write_1bit(0x1 & (val >> 1), 17);
    __write_1bit(0x1 & (val >> 2), 27);
    __write_1bit(0x1 & (val >> 3), 22);
    __write_1bit(0x1 & (val >> 4), 10);

    //2P LED
    __write_1bit(0x1 & (val >> 5), 14);
    __write_1bit(0x1 & (val >> 6), 15);
    __write_1bit(0x1 & (val >> 7), 18);
    __write_1bit(0x1 & (val >> 8), 8);
    __write_1bit(0x1 & (val >> 9), 7);

    return len_to_copy;
}

static int __init led_init(void)
{
    major = register_chrdev(0, DEVICE_NAME, &led_fops);
    if(major < 0 ){
        pr_info("Registering led device failed with %d.\n", major);
        return major;
    }

    pr_info("This device was assigned major number %d. \n", major);

    cls = class_create(DEVICE_NAME);

    device_create(cls, NULL, MKDEV(major, 0), NULL, DEVICE_NAME);

    pr_info("Device created on /dev/%s \n", DEVICE_NAME);

    /*GPIO address mapping*/
    gpfsel0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x00, 4);
    gpfsel1 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x04, 4);
    gpfsel2 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x08, 4);
    gpset0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x1C, 4);
    gpclr0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x28, 4);

    /* FSEL 4, 7, 8, 10, 14, 15, 17, 18, 22, 27 */
    /* GPFSEL0: FSEL4(14-12) FSEL7(23-21) FSEL8(26-24) */
    *gpfsel0 = (*gpfsel0 & ~(0x7 << 12)) | (0x1 << 12);
    *gpfsel0 = (*gpfsel0 & ~(0x7 << 21)) | (0x1 << 21);
    *gpfsel0 = (*gpfsel0 & ~(0x7 << 24)) | (0x1 << 24);
    /* GPFSEL1: FSEL10(2-0) FSEL14(14-12) FSEL15(17-15) FSEL17(23-21) FSEL18(26-24) */
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 0)) | (0x1 << 0);
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 12)) | (0x1 << 12);
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 15)) | (0x1 << 15);
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 21)) | (0x1 << 21);
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 24)) | (0x1 << 24);
    /* GPFSEL2: FSEL22(8-6) FSEL27(23-21) */
    *gpfsel2 = (*gpfsel2 & ~(0x7 << 6)) | (0x1 << 6);
    *gpfsel2 = (*gpfsel2 & ~(0x7 << 21)) | (0x1 << 21);

    *gpclr0 = (1 << 4) | (1 << 17) | (1 << 27) | (1 << 22) | (1 << 10)
            | (1 << 14) | (1 << 15) | (1 << 18) | (1 << 8) | (1 << 7);

    return 0;
}

static void __exit led_exit(void)
{
    device_destroy(cls, MKDEV(major, 0));
    class_destroy(cls);
    unregister_chrdev(major, DEVICE_NAME);

    iounmap(gpfsel0);
    iounmap(gpfsel1);
    iounmap(gpfsel2);
    iounmap(gpset0);
    iounmap(gpclr0);

}

module_init(led_init);
module_exit(led_exit);

MODULE_LICENSE("GPL");
