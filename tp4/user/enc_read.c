#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>

int main(void)
{
    int fl = open("/dev/encoder0", O_RDONLY);
    int fr = open("/dev/encoder1", O_RDONLY);
    if (fl < 0 || fr < 0) { perror("open"); return 1; }

    int pos_l = 0, pos_r = 0;
    for (int i = 0; i < 100; i++) {
        int32_t dl, dr;
        read(fl, &dl, sizeof(dl));
        read(fr, &dr, sizeof(dr));
        pos_l += dl;
        pos_r += dr;
        printf("\rgauche: %5d   droite: %5d   ", pos_l, pos_r);
        fflush(stdout);
        usleep(100000);
    }
    printf("\n");
    return 0;
}
