#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <time.h>
#include <sys/mman.h>
int main(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    volatile uint32_t *s = mmap(NULL, 0x1000, PROT_READ, MAP_SHARED, fd, 0xff201000);
    time_t t = s[1];
    printf("id=0x%08x  genere le : %s", s[0], ctime(&t));
    return 0;
}
