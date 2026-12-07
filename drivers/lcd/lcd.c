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

#include "../../include/pong_dev.h" //LCD_MAGIC, LCD_CLEAR (응용과 같이 씀)

#define DEVICE_NAME "lcd"
#define GPIO_BASE_ADDR 0xFE200000

static int major;
static struct class *cls;

/*Covers GPIO pin D7(13) D6(6) D5(3) D4(2)
E(5) RS(11)*/
static volatile uint32_t *gpfsel0;
static volatile uint32_t *gpfsel1;
static volatile uint32_t *gpset0;
static volatile uint32_t *gpclr0;

/*Prototypes*/
static int lcd_open(struct inode *, struct file *);
static int lcd_release(struct inode *, struct file *);
static ssize_t lcd_write(struct file *, const char __user *, size_t, loff_t *);
static long lcd_ioctl(struct file*, unsigned int, unsigned long);


static struct file_operations lcd_fops = {
    .open = lcd_open,
    .release = lcd_release,
    .write = lcd_write,
    .unlocked_ioctl = lcd_ioctl,
};


/* LCD_MAGIC, LCD_CLEAR 는 pong_dev.h 에 있음 */

static int lcd_open(struct inode *inode, struct file *file)
{
    pr_info("Device driver %s is opened.\n", DEVICE_NAME);

    return 0;
}

static int lcd_release(struct inode *inode, struct file *file)
{
     pr_info("Device driver %s is close.\n", DEVICE_NAME);

    return 0;
}


static inline void __write_1bit(uint8_t b, int gpio_pin)
{
    *gpset0 = (0x1 & b) << gpio_pin;
    *gpclr0 = (0x1 & !b) << gpio_pin;
}

static void __write_low_4bits(uint8_t data)
{
    //E(5): Enable set
    __write_1bit(1,5);
    udelay(1);

    //D4
    __write_1bit(0x1 & data, 2);
    //D5
    __write_1bit(0x1 & (data >> 1), 3);
    //D6
    __write_1bit(0x1 & (data >> 2), 6);
    //D7
    __write_1bit(0x1 & (data >> 3), 13);

    udelay(1);

    //E(5): Enable clear
    __write_1bit(0,5);
    udelay(1);

    udelay(100);
}

static void send_cmd(uint8_t cmd)
{
    //RS(11): Resister select 0(instruction)
    __write_1bit(0, 11);

    // IR7-4
    __write_low_4bits(cmd >> 4);

    // IR3-0
    __write_low_4bits(cmd);
}

static void send_data(uint8_t cmd)
{
    //RS(11): Resister select 1(data)
    __write_1bit(1, 11);

    // IR7-4
    __write_low_4bits(cmd >> 4);

    // IR3-0
    __write_low_4bits(cmd);
}

static ssize_t lcd_write(struct file *filp, const char __user *bbuf, size_t len, loff_t *off)
{
    int len_to_copy, i, res;
    uint8_t ksbuf[32];
	memset(ksbuf, ' ', sizeof(ksbuf));
    len_to_copy = min(sizeof(ksbuf), len);
    res = copy_from_user(ksbuf, bbuf, len_to_copy);
    if(res > 0){
        return -EINVAL;
    }

    // Cursor to pos 0x00 IR(1000 0000)
    send_cmd(0x80);
    msleep(1);

    //Write upper 16 chars
    for(i=0; i< 16; i++){
        send_data(ksbuf[i]);
    }

    //Cusor to pos 0x40 IR(1100 0000)
    send_cmd(0xC0);
    msleep(1);

    //Write lower 16 chars
    for(i=16; i<32; i++){
        send_data(ksbuf[i]);
    }

    return len_to_copy;
}

static long lcd_ioctl(struct file* filp, unsigned int cmd, unsigned long data)
{
    switch(cmd){
        case LCD_CLEAR:
        //Clear display
        send_cmd(0x01);
        msleep(1);
        break;
        default:
        return -EINVAL;
    }

    return 0;
}
static void __lcd_init(void)
{
    msleep(10);

    //function set -> force 8bit
    send_cmd(0x30);
    msleep(1);

    //function set -> 4bit mode switch
    //0010 bb-- -> 8bit mode 0010 -> switch -> bb-- after sending 4bits
    //watis for lower 4bit
    //1st send: 0000, 2nd send: 0010 -> 0x02

    //8bit mode send 0000 0000, then 0010 0000 -> 4bit mode switching
    send_cmd(0x02);
    msleep(1);

    //4bit mode
    send_cmd(0x28);

    //display control
    send_cmd(0x0F);

    // cursor shift
    send_cmd(0x14);

    //entry mode
    send_cmd(0x06);

    //clear display
    send_cmd(0x01);
    msleep(1);

    //return home
    send_cmd(0x02);
    msleep(1);
}

static int __init lcd_init(void)
{
    major = register_chrdev(0, DEVICE_NAME, &lcd_fops);
    if(major < 0 ){
        pr_info("Registering lcd device failed with %d.\n", major);
        return major;
    }

    pr_info("This device was assigned major number %d. \n", major);

    cls = class_create(DEVICE_NAME);

    device_create(cls, NULL, MKDEV(major, 0), NULL, DEVICE_NAME);

    pr_info("Device created on /dev/%s \n", DEVICE_NAME);

    /*GPIO address mapping*/
    gpfsel0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x00, 4);
    gpfsel1 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x04, 4);
    gpset0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x1C, 4);
    gpclr0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x28, 4);

    /* FSEL D4(2) D5(3) E(5) D6(6) RS(11) D7(13)*/

    *gpfsel0 = (*gpfsel0 & ~(0x7 << 6)) | (0x1 << 6);
    *gpfsel0 = (*gpfsel0 & ~(0x7 << 9)) | (0x1 << 9);
    *gpfsel0 = (*gpfsel0 & ~(0x7 << 15)) | (0x1 << 15);
    *gpfsel0 = (*gpfsel0 & ~(0x7 << 18)) | (0x1 << 18);
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 3)) | (0x1 << 3);
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 9)) | (0x1 << 9);

    /* GPFSEL0 setting FSEL2 bits 8-6 set to 001 ... GPFSEL1 setting FSEL13 bits 11-9 set to 001*/
    *gpclr0 = (1 << 2) | (1 << 3) | (1 << 5) |(1 << 6) |(1 << 11) |(1 << 13);


    // lcd clear
    __lcd_init();

    return 0;
}


static void __exit lcd_exit(void)
{
    device_destroy(cls, MKDEV(major, 0));
    class_destroy(cls);
    unregister_chrdev(major, DEVICE_NAME);

    iounmap(gpfsel0);
    iounmap(gpfsel1);
    iounmap(gpset0);
    iounmap(gpclr0);

}



module_init(lcd_init);
module_exit(lcd_exit);

MODULE_LICENSE("GPL");
