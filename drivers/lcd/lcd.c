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

/*
 * 4비트 한 번 보내기
 *   LCD 는 E 가 HIGH → LOW 로 떨어지는 순간 D4~D7 을 읽는다.
 *   그래서 ① 데이터(와 RS)를 먼저 올려 두고 ② E 를 올렸다가 ③ 내린다.
 *   데이터시트 최소값은 수백 ns 지만, 호환 칩(ST7066 등)이나 3.3V 신호에서는
 *   더 느릴 수 있어서 넉넉하게 us 단위로 기다린다.
 */
static void __write_low_4bits(uint8_t data)
{
    //D4
    __write_1bit(0x1 & data, 2);
    //D5
    __write_1bit(0x1 & (data >> 1), 3);
    //D6
    __write_1bit(0x1 & (data >> 2), 6);
    //D7
    __write_1bit(0x1 & (data >> 3), 13);
    udelay(2);                  //데이터·RS 가 자리 잡을 시간 (setup)

    //E(5): Enable set
    __write_1bit(1,5);
    udelay(5);                  //E 펄스 폭

    //E(5): Enable clear → 이 순간 LCD 가 데이터를 읽음
    __write_1bit(0,5);
    udelay(2);                  //E 가 내려간 뒤 데이터 유지 (hold)

    udelay(100);                //명령 처리 시간 (대부분 37us)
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
        msleep(2);              //clear 는 1.52ms 걸려서 여유 있게 2ms
        break;
        default:
        return -EINVAL;
    }

    return 0;
}
/* 명령의 상위 4비트만 한 번 보냄 (초기화 때 LCD 가 아직 8비트 모드일 수 있어서 반쪽씩 보내야 함) */
static void send_nibble_cmd(uint8_t nibble)
{
    //RS(11): Resister select 0(instruction)
    __write_1bit(0, 11);
    __write_low_4bits(nibble);
}

/*
 * HD44780 데이터시트의 4비트 초기화 순서 (Initializing by Instruction)
 *   LCD 가 8비트 모드든, 4비트 모드 중간이든 어떤 상태에서 시작해도
 *   0x3 을 세 번 보내면 8비트 모드로 맞춰지고, 그다음 0x2 로 4비트 모드에 들어감
 */
static void __lcd_init(void)
{
    msleep(50);                 //전원 켜진 뒤 40ms 이상 기다림

    send_nibble_cmd(0x3);       //function set (8bit) 1회
    msleep(5);                  //4.1ms 이상
    send_nibble_cmd(0x3);       //2회
    udelay(150);                //100us 이상
    send_nibble_cmd(0x3);       //3회 → 이제 확실히 8비트 모드
    udelay(150);
    send_nibble_cmd(0x2);       //4비트 모드로 전환
    udelay(150);

    //여기부터 4비트 모드: 명령을 상위·하위 4비트 두 번에 나눠 보냄
    send_cmd(0x28);             //function set: 4bit, 2줄, 5x8 글꼴
    send_cmd(0x08);             //display off
    send_cmd(0x01);             //clear display (1.52ms 걸림)
    msleep(2);
    send_cmd(0x06);             //entry mode: 글자 쓰면 커서 오른쪽으로
    send_cmd(0x0C);             //display on, 커서·깜빡임 끔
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
