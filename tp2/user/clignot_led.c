#include "stdio.h"
#include "unistd.h"
#include "fcntl.h"

int main(void){
        int fd = open("/sys/class/leds/hps_led0/brightness", O_WRONLY);
        if (fd<0){
                perror("open");
                return 1;
        }
 
        for (int i = 0; 1< 10; i++){
                write(fd, "1", 1);
                lseek(fd, 0, SEEK_SET);
                sleep(1);
                write(fd, "0", 1);
                lseek(fd,0, SEEK_SET);
                sleep(1);
        }
 
        close(fd);
        return 0;
}

