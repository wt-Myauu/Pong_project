/*
 * test_buzzer.c — /dev/buzzer 동작 확인
 *
 * 사용법
 *   sudo ./test_buzzer         # 효과음 패턴 6가지를 차례로 울림 (sound.c 의 계획과 같은 패턴)
 */
#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "../../../include/pong_dev.h"

static int fd;

/* on_ms 동안 울리고 off_ms 동안 쉬기를 n 번 */
static void beep(int n, int on_ms, int off_ms)
{
    int i;

    for(i=0; i<n; i++){
        ioctl(fd, BUZZER_ON);
        usleep(on_ms * 1000);
        ioctl(fd, BUZZER_OFF);
        usleep(off_ms * 1000);
    }
}

int main(void)
{
    fd = open("/dev/buzzer", O_WRONLY);
    if(fd < 0){
        perror("open /dev/buzzer");
        return 1;
    }

    printf("countdown\n");  beep(3, 100, 900);
    printf("hit\n");        beep(1, 30, 500);
    printf("miss\n");       beep(1, 600, 500);
    printf("levelup\n");    beep(2, 80, 80);   usleep(500000);
    printf("gameover\n");   beep(3, 400, 200); usleep(300000);
    printf("newrecord\n");  beep(4, 60, 60);

    /* write() 로도 켜고 끌 수 있는지 확인 */
    printf("write on/off\n");
    write(fd, "\1", 1);
    usleep(200000);
    write(fd, "\0", 1);

    close(fd);
    return 0;
}
