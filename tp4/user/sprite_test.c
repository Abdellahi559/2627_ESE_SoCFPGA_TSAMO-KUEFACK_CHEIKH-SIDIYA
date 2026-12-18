#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

#define SPRITES_BASE 0xff208000
#define SPRITES_SPAN 0x800

/* Index des registres (en mots de 32 bits) */
#define CTRL     (0x400 / 4)
#define IRQ_ACK  (0x404 / 4)
#define COMMIT   (0x408 / 4)
#define FRAME    (0x40C / 4)
#define BG_COLOR (0x410 / 4)

static volatile uint32_t *regs;

static void sprite(int n, int x, int y, int w, int h, uint32_t rgb)
{
    regs[n * 4 + 0] = ((uint32_t)y << 16) | (x & 0xFFFF);
    regs[n * 4 + 1] = ((uint32_t)h << 16) | (w & 0xFFFF);
    regs[n * 4 + 2] = rgb & 0xFFFFFF;
}

static void wait_frame(void)
{
    uint32_t f = regs[FRAME];
    while (regs[FRAME] == f)
        usleep(500);
}

int main(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { perror("open"); return 1; }
    regs = mmap(NULL, SPRITES_SPAN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, SPRITES_BASE);
    if (regs == MAP_FAILED) { perror("mmap"); return 1; }

    /* 1. Fond + 3 sprites */
    regs[BG_COLOR] = 0x000040;                        /* bleu fonce */
    sprite(0, 100, 100, 200, 200, 0xFF0000);          /* carre rouge (devant) */
    sprite(1, 200, 150, 400, 100, 0x00FF00);          /* rectangle vert (derriere) */
    sprite(2,   0, 680, 1280, 40, 0xFFFFFF);          /* bande blanche en bas */

    /* 2. Relecture d'un registre */
    printf("relecture sprite 0 : pos=0x%08x taille=0x%08x couleur=0x%06x\n",
           regs[0], regs[1], regs[2]);

    /* 3. COMMIT */
    regs[COMMIT] = 1;
    printf("commit en attente juste apres : %u\n", regs[COMMIT] & 1);
    usleep(50000);
    printf("commit en attente apres 50 ms : %u (doit etre 0)\n", regs[COMMIT] & 1);

    /* 4. Frequence des frames */
    uint32_t f0 = regs[FRAME];
    sleep(1);
    printf("frames en 1 s : %u (attendu : environ 60)\n", regs[FRAME] - f0);
    printf("interruption en attente (IRQ_ACK) : %u (doit etre 1)\n", regs[IRQ_ACK] & 1);

    /* 5. Animation : le carre rouge se deplace pendant 5 s */
    int x = 100, dx = 8;
    for (int i = 0; i < 300; i++) {
        wait_frame();
        x += dx;
        if (x < 0 || x > 1280 - 200) dx = -dx;
        sprite(0, x, 100, 200, 200, 0xFF0000);
        regs[COMMIT] = 1;
    }
    printf("fin de l'animation\n");
    return 0;
}
