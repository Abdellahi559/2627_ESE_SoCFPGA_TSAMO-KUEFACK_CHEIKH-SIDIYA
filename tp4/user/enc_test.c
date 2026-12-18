#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

int main(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { perror("open"); return 1; }

    volatile uint32_t *lw = mmap(NULL, 0x8000, PROT_READ | PROT_WRITE,
                                 MAP_SHARED, fd, 0xff200000);
    if (lw == MAP_FAILED) { perror("mmap"); return 1; }

    volatile uint32_t *left  = lw + 0x6000 / 4;
    volatile uint32_t *right = lw + 0x7000 / 4;
    int total_left = 0, total_right = 0;

    for (int i = 0; i < 20; i++) {
        int32_t dl = (int32_t)*left;    /* lecture = remise a zero */
        int32_t dr = (int32_t)*right;
        total_left  += dl;
        total_right += dr;
        printf("gauche: delta=%4d total=%5d | droite: delta=%4d total=%5d\n",
               dl, total_left, dr, total_right);
        sleep(1);
    }
    return 0;
}
