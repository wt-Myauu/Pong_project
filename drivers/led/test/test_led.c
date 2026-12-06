/*
 * test_led.c — /dev/led 동작 확인
 *
 * 사용법
 *   sudo ./test_led            # 한 개씩 차례로 켜기 → 전부 켜기 → 목숨 줄이기 → 전부 끄기
 *   sudo ./test_led 0x3FF      # 10비트 값을 그대로 출력 (bit0~4 = 1P, bit5~9 = 2P)
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int fd;

static void set_leds(uint16_t bits)
{
    if(write(fd, &bits, 2) < 0){
        perror("write");
        exit(1);
    }
}

int main(int argc, char *argv[])
{
    int i;

    fd = open("/dev/led", O_WRONLY);
    if(fd < 0){
        perror("open /dev/led");
        return 1;
    }

    if(argc > 1){
        set_leds((uint16_t)strtol(argv[1], NULL, 0));
        close(fd);
        return 0;
    }

    /* 1. 한 개씩 차례로 (배선 순서 확인용: 1P 위→아래, 2P 위→아래) */
    for(i=0; i<10; i++){
        printf("bit%d\n", i);
        set_leds(1 << i);
        usleep(400000);
    }

    /* 2. 전부 켜기 (죽은 LED 확인) */
    printf("all on\n");
    set_leds(0x3FF);
    sleep(1);

    /* 3. 2P 경기처럼 양쪽 목숨을 하나씩 줄이기 */
    for(i=5; i>=0; i--){
        uint16_t life = (1 << i) - 1; //아래 i비트 켜기
        printf("life %d\n", i);
        set_leds(life | (life << 5));
        usleep(500000);
    }

    set_leds(0);
    close(fd);
    return 0;
}
