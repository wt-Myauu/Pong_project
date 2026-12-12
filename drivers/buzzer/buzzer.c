/*
 * buzzer.c — 액티브 부저 드라이버 (GPIO9)
 * 요구사항 F-02, F-05, F-17
 *
 * ===================== 부저 작동 원리 — 사전 지식 =====================
 *
 * 1. 액티브 부저 vs 패시브 부저
 *    - 액티브 부저: 안에 발진 회로가 들어 있어 전원(DC)만 주면 정해진 음이 남
 *      → 핀을 HIGH 로 두면 울리고, LOW 로 두면 멈춤. 음 높이는 못 바꿈
 *    - 패시브 부저: 발진 회로가 없어 PWM 같은 주파수 신호를 줘야 소리가 남
 *      → 주파수를 바꾸면 음 높이도 바뀜
 *    - 이 프로젝트는 액티브 부저 → 효과음은 응용(사운드 스레드)이
 *      "켜고 끄는 길이·횟수"로 구분함
 *
 * 2. 트랜지스터 스위치 회로 (왜 GPIO 에 부저를 바로 꽂지 않는가)
 *    - GPIO 핀은 3.3V, 수 mA 정도만 안전하게 낼 수 있음
 *      부저는 5V 에서 수십 mA 를 먹으므로 직접 구동하면 핀이 상할 수 있음
 *    - 그래서 NPN 트랜지스터를 "전자 스위치"로 씀
 *      베이스(B)에 작은 전류 → 컬렉터(C)-이미터(E) 사이로 큰 전류가 흐름
 *    - 회로 (보드 A 배선도, reference file/GPIO 맵.png)
 *        GPIO9 ─▶ 1kΩ ─▶ NPN 트랜지스터(S8050) B
 *                        C ─▶ 부저 -다리,  부저 +다리 ─▶ 5V
 *                        E ─▶ GND
 *      1kΩ 은 베이스 전류를 제한하는 저항
 *    - 결과: GPIO9 HIGH = 트랜지스터 ON = 부저 울림 / LOW = 멈춤
 *
 * 3. GPIO 레지스터 제어 (BCM2711, 라즈베리파이 4)
 *    - GPIO 는 메모리 주소에 붙은 레지스터를 읽고 써서 제어함 (Memory-Mapped I/O)
 *      GPIO 베이스 물리 주소 = 0xFE200000
 *    - 쓰는 레지스터 3개
 *        GPFSEL0 (+0x00): 핀 0~9 의 기능 선택. 핀마다 3비트 → 001 = 출력  ;; 000 은 입력모드, 001은 출력모드. 
 *                         GPIO9 는 9*3 = 27번 비트부터
 *        GPSET0  (+0x1C): 출력으로 설정된 핀에 HIGH 신호를 내보냄. 
 *        GPCLR0  (+0x28): 출력으로 설정된 핀에 LOW 신호를 내보냄.
 *    - SET/CLR 는 "한 번 쓰기"로 끝나서 읽고-고치고-쓰기가 없음
 *      → 여러 프로세스가 동시에 불러도 섞이지 않아 mutex 가 필요 없음
 *    - GPIO9 는 SPI MISO 와 겸용 핀 → SPI 를 켜 두면 안 됨 (기본값은 꺼짐) , SPI = 기판내 단거리 통신을 위해 쓰이는 핀으로써, 주변 장치간 단거리 데이터를 전송할 때 쓰인다.
 *
 * 4. 커널에서 하드웨어 주소 쓰기: ioremap 과 volatile
 *    - 커널 코드는 가상 주소로 동작하므로 물리 주소를 바로 못 씀
 *      ioremap() 으로 물리 주소 → 커널 가상 주소로 매핑하고, (물리주소를 누구나 쓰면 시스템을 망가뜨릴수 있으니까 
 *      가상 주소공간 중 비어있는 곳을 매핑 해야한다는거임 ) 끝나면 iounmap()
 *    - 포인터에 volatile 을 붙여 컴파일러가 레지스터 접근을
 *      최적화로 없애거나 순서를 바꾸지 못하게 함
 *
 * 5. 캐릭터 디바이스 드라이버 구조
 *      (캐릭터 디바이스 드라이버 = 데이터를 바이트 단위로 순서대로 주고받는 장치를 다루는 드라이버. 바이트, 순차 접근.
 *        캐릭터 디바이스 드라이버는 하드웨어를 /dev/xxx 파일로 보이게 하고, 그 파일에 대한 open, write, ioctl 같은 호출을 실제 레지스터 조작으로 바꿔 주는 커널 모듈.)
 *    - register_chrdev() : major 번호: 커널이 장치와 드라이버를 짝지을 때 쓰는 번호. 
 *                          를 받고 file_operations 를 커널에 등록, file_operations = 응용이 부르는 함수와 드라이버 함수를 연결하는 표.
 * 
 *    - class_create() + device_create() : /dev/buzzer 파일을 자동으로 만듦 
 *    - file_operations : 응용의 open/close/write/ioctl 호출이
 *                        각각 buzzer_open/release/write/ioctl 로 연결됨
 *    - module_init / module_exit : insmod / rmmod 때 실행되는 함수
 *
 * 6. 응용 ↔ 드라이버 인터페이스
 *    - ioctl(fd, BUZZER_ON) 이면 켜고, ioctl(fd, BUZZER_OFF) 이면 끔
 *     - ioctl 이란, 장치에 명령을 내릴 때 쓰는 함수. read 와 write 로 표현하기 애매한 동작들, 예를들어 부저 켜기 끄기, 화면 지우기, 화면 해상도 따오기를 명령번호+인자로 깔끔하게
 *      받아 올 수 있음.
 *      명령 번호(BUZZER_MAGIC, BUZZER_ON, BUZZER_OFF)는 응용과 같이 쓰도록
 *      include/pong_dev.h 에 둠
 *    - write() 로 1바이트를 보내도 됨 (0 = 끔, 0 이 아니면 켬) : ioctl 말고 write로 1을 보내도 켜고 끌수 있다는거임.
 *      유저 공간 포인터는 직접 읽으면 안 되고 get_user() 로 복사해야 함 // 주소가 정말 유저 영역에 있는 건지 검사 해야함..
 *
 * 7. 안전 처리 (소리가 멈추지 않는 상황 막기)
 *    - 적재(init): 출력으로 바꾸기 전에 먼저 LOW → 적재 순간 "삑" 방지
 *    - release(close): 응용이 켠 채로 죽어도 계속 울리지 않도록 끔
 *    - 제거(exit): 모듈을 내릴 때도 끔
 * =====================================================================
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

#include "../../include/pong_dev.h" //어떤 상황에서 부저를 켜고 끌지 지정하기 위한 헤더 파일, 6번 참조.

#define DEVICE_NAME "buzzer" //디바이스 이름.
#define GPIO_BASE_ADDR 0xFE200000 //라즈베리 4 베이스 어드레스. GPIO 구역의 시작 주소

static int major; // 메이저 번호를 담을 int
static struct class *cls; // 포인터 선언.

/*Covers GPIO pin 9(BUZZER)*/
static volatile uint32_t *gpfsel0; //GPIO핀 9번에 대한 기능. 001은 출력모드, 000은 입력모드.
static volatile uint32_t *gpset0; // 하이로 만듬 0x1C
static volatile uint32_t *gpclr0; // 로우로 만듬 0x28

/*Prototypes*/
static int buzzer_open(struct inode *, struct file *); 
static int buzzer_release(struct inode *, struct file *);
static ssize_t buzzer_write(struct file *, const char __user *, size_t, loff_t *);
static long buzzer_ioctl(struct file*, unsigned int, unsigned long); //read, write로 명령하기 애매한 조작을 할 때 사용

static struct file_operations buzzer_fops = { //응용이 부르는 함수와 드라이버 함수를 연결하는 표. 
    .open = buzzer_open,
    .release = buzzer_release,
    .write = buzzer_write,
    .unlocked_ioctl = buzzer_ioctl,
};
// 매직 넘버란, 이 명령은 어느 장치용인가를 나타내는 식별 글자. 명령 번호를 B-0 과 같이 이어주는거.
/* ioctl 매직 넘버와 명령(BUZZER_MAGIC, BUZZER_ON, BUZZER_OFF)은 응용과 같이 쓰도록 pong_dev.h 에 두었음 */

static int buzzer_open(struct inode *inode, struct file *file) 
// inode 안에는 파일 자체의 정보(major, minor 등 이 들어 있으며 iminor로 어떤 장치인지 구분 가능.)
// 이번 open 의 정보는 file 안에 들어 있음. 열기모드, 파일 위치 등..
{
    pr_info("Device driver %s is opened.\n", DEVICE_NAME);

    return 0;
}

static int buzzer_release(struct inode *inode, struct file *file)
{
    *gpclr0 = (0x1 << 9); //GPIO 핀 9번을 LOW로 만들어 부저를 끄는 코드. 1을 쓴 비트의 핀 = 9번 핀을 LOW로 바꿈. 9가 아니라 8이면 8번 GPIO 임.

    pr_info("Device driver %s is close.\n", DEVICE_NAME);

    return 0;
}

/*
 * GPSET0/GPCLR0 쓰기는 레지스터 한 번 쓰기라서 여러 프로세스가 동시에 불러도
 * 섞일 중간 상태가 없음 → 이 드라이버는 mutex 가 필요 없음
 */
static inline void __write_1bit(uint8_t b, int gpio_pin) // b가 1이면 High, 0이면 Low로 만드는 함수.
{
    *gpset0 = (0x1 & b) << gpio_pin;
    *gpclr0 = (0x1 & !b) << gpio_pin;
}

static ssize_t buzzer_write(struct file *filp, const char __user *buff, size_t len, loff_t *off)
{
//     2. 왜 byteval = *buff;로 바로 읽으면 안 되나?
// buff는 응용이 준 주소라서 믿을 수 없습니다.

// 응용이 넘긴 주소	*buff로 직접 읽으면	                    get_user를 쓰면
// 정상 주소	대개 동작은 함 (최신 CPU는 이것도 막음)	        ✔ 복사 성공
// NULL이나 엉터리 주소	커널 Oops / 패닉 💥	-EFAULT 반환,        커널은 멀쩡
// 커널 메모리 주소 (악의적)	커널 데이터를 읽어 버림 → 보안 구멍	유저 영역이 아니라서 거부
// get_user가 내부에서 해 주는 일:

// 주소 검사: 정말 유저 공간 주소인지 확인
// 안전한 접근: 읽다가 문제가 생겨도 커널이 죽지 않고 에러 값으로 돌아오게 처리
// 복사: 값을 커널 변수에 담음
    uint8_t byteval;

    if(len == 0){
        return 0;
    }

    if(get_user(byteval, buff) != 0){ ///get_user란, 응용프로그램 메모리의 값 1개를 커널 변수로 복사해옴 가져온, 응용 프로그램이 write 로 보는 1바이트 값.
        pr_alert("Copy from user failed \n");
        return -EFAULT;
    }

    __write_1bit(byteval != 0, 9); //BUZZER(9): 0 이 아니면 켬. 유저에서 불러온 값이 1 ~ 255로 무엇이든지 켜지도록 만듬.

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

    //메이저 번호를 빈 커널 번호로 자동 매핑.
    major = register_chrdev(0, DEVICE_NAME, &buzzer_fops);  // 0이고 성공이면 배정된 메이저 번호를 리턴. 모듈이 살아 있는 동안 계속 존재해야 합니다. 그래서 함수 안 지역 변수가 아니라 static 전역 변수로 둡니다.
    if(major < 0 ){
        pr_err("Registering buzzer device failed with %d.\n", major);
        return major;
    }

    pr_info("This device was assigned major number %d. \n", major);

    cls = class_create(DEVICE_NAME); // 버저 클래스를 만들고, 실패하면 에러코드 /sys/class/buzzer/를 만들고 그 클래스 객체의 주소를 돌려줍니다.
    if(IS_ERR(cls)){
        ret = PTR_ERR(cls);
        pr_err("class_create failed with %d.\n", ret);
        goto err_class;
    }

    dev = device_create(cls, NULL, MKDEV(major, 0), NULL, DEVICE_NAME); // 버저 클래스 아래에 장치 하나를 등록해서 /dev/buzzer 파일이 생기도록 하는 함수.
    //바로 앞에서 만든 "buzzer" 클래스. 이 클래스 아래에 장치를 만듦 → /sys/class/buzzer/buzzer/
    // 부모 장치 없음
    // 장치 번호.
    // 장치에 붙여 둘 개인 데이터 포인터.
    // 아래에 생길 파일 이름.

    if(IS_ERR(dev)){
        ret = PTR_ERR(dev);
        pr_err("device_create failed with %d.\n", ret);
        goto err_device;
    }

    pr_info("Device created on /dev/%s \n", DEVICE_NAME);

    /*GPIO address mapping*/
    gpfsel0 = (uint32_t*)ioremap(GPIO_BASE_ADDR + 0x00, 4); // GPIO 레지스터 3개의 물리주소를 커널이 쓰는 가상 주소로 바꿔 포인터 매핑 . 크기: 4바이트 (레지스터 1개 = 32비트)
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
    *gpfsel0 = (*gpfsel0 & ~(0x7 << 27)) | (0x1 << 27); // 마스크, GPIO9 가 쓰는 3비트만 001로 바꿈. 다른 레지스터를 망가뜨리지 않으려고함.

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
