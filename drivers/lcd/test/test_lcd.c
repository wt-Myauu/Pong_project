/*
 * test_lcd.c — /dev/lcd 동작 확인
 *
 * 사용법
 *   sudo ./test_lcd                    # 데모 (두 줄 출력 → 점수 갱신 → 카운트다운)
 *   sudo ./test_lcd "HELLO" "WORLD"    # 1행, 2행에 글자 출력
 *
 * write() 한 번에 32바이트 = 1행 16글자 + 2행 16글자 (pong_dev.h 참고)
 * 아무것도 안 보이면 명암 가변저항부터 돌려 봄 (글자가 있어도 명암이 안 맞으면 안 보임)
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "../../../include/pong_dev.h"

static int fd;

/* 1행, 2행 문자열을 16칸씩 공백으로 채워 32바이트로 만들어 보냄 */
static void lcd_print(const char *line1, const char *line2)
{
    char buf[33];

    snprintf(buf, sizeof(buf), "%-16.16s%-16.16s", line1, line2);
    write(fd, buf, 32);
}

int main(int argc, char *argv[])
{
    char l1[17], l2[17];
    int i;

    fd = open("/dev/lcd", O_WRONLY);
    if(fd < 0){
        perror("open /dev/lcd");
        return 1;
    }

    ioctl(fd, LCD_CLEAR);

    if(argc > 1){
        lcd_print(argv[1], argc > 2 ? argv[2] : "");
        close(fd);
        return 0;
    }

    /* 1. 두 줄 출력 */
    lcd_print("PONG ARENA", "LCD TEST");
    sleep(2);

    /* 2. 32칸 전부 채우기 (빠진 칸 확인) */
    write(fd, "0123456789ABCDEFghijklmnopqrstuv", 32);
    sleep(2);

    /* 3. 게임 중 점수·레벨 갱신 */
    for(i=0; i<=10; i++){
        snprintf(l1, sizeof(l1), "SCORE: %4d", i * 3);
        snprintf(l2, sizeof(l2), "LEVEL: %2d", i / 5 + 1);
        lcd_print(l1, l2);
        usleep(300000);
    }

    /* 4. 카운트다운 */
    for(i=3; i>=1; i--){
        snprintf(l1, sizeof(l1), "       %d", i);
        lcd_print(l1, "");
        sleep(1);
    }
    lcd_print("     START!", "");

    close(fd);
    return 0;
}
