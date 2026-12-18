#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

int main(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { perror("open"); return 1; }
    volatile uint32_t *pio = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE,
                                  MAP_SHARED, fd, 0xff205000);
    if (pio == MAP_FAILED) { perror("mmap"); return 1; }

    for (int i = 0; i < 20; i++) {
        printf("data=0x%x  mask=0x%x  edge=0x%x\n", pio[0], pio[2], pio[3]);
        sleep(1);
    }
    return 0;
}
