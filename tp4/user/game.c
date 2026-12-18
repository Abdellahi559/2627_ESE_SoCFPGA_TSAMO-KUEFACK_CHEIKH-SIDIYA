#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>

#define W 1280
#define H 720

/* Sprites */
#define S_BALL    0
#define S_PAD_L   1
#define S_PAD_R   2
#define S_BRICK   3      /* 3..22 */
#define NB_BRICKS 20
#define S_SCORE_L 23     /* 23..32 */
#define S_SCORE_R 33     /* 33..42 */
#define WIN       10

/* Dimensions */
#define B   16           /* balle */
#define PW  15           /* raquette */
#define PH  120
#define PLX 40
#define PRX (W - 40 - PW)
#define ENC_GAIN 12      /* pixels par pas d'encodeur */

static uint32_t spr[64 * 4];      /* image des 64 sprites (zone 0x000..0x3FF de l'IP) */
static volatile int running = 1;

static void stop(int sig) { (void)sig; running = 0; }

static void sprite(int n, int x, int y, int w, int h, uint32_t rgb)
{
    spr[n * 4 + 0] = ((uint32_t)y << 16) | (x & 0xFFFF);
    spr[n * 4 + 1] = ((uint32_t)h << 16) | (w & 0xFFFF);
    spr[n * 4 + 2] = rgb & 0xFFFFFF;
    spr[n * 4 + 3] = 0;
}
static void hide(int n) { sprite(n, 0, 0, 0, 0, 0); }

/* Briques : 2 colonnes x 10 lignes au centre */
static int bx_[NB_BRICKS], by_[NB_BRICKS], alive[NB_BRICKS];
#define BW 20
#define BH 60
static void reset_bricks(void)
{
    for (int i = 0; i < NB_BRICKS; i++) {
        bx_[i] = (i % 2) ? 650 : 610;
        by_[i] = 10 + (i / 2) * 71;
        alive[i] = 1;
    }
}

static int overlap(int ax, int ay, int aw, int ah, int cx, int cy, int cw, int ch)
{
    return ax < cx + cw && ax + aw > cx && ay < cy + ch && ay + ah > cy;
}

int main(void)
{
    int fg = open("/dev/game", O_RDWR);
    int fl = open("/dev/encoder0", O_RDONLY);
    int fr = open("/dev/encoder1", O_RDONLY);
    if (fg < 0 || fl < 0 || fr < 0) { perror("open"); return 1; }
    signal(SIGINT, stop);

    uint32_t bg = 0x000020, one = 1;
    pwrite(fg, &bg, 4, 0x410);

    int pl = (H - PH) / 2, pr = (H - PH) / 2;      /* raquettes */
    int x = W / 2 - B / 2, y = H / 2, vx = 7, vy = 3; /* balle */
    int score_l = 0, score_r = 0;
    uint32_t frame, last = 0, missed = 0;
    reset_bricks();
    memset(spr, 0, sizeof(spr));

    while (running) {
        /* 1. Attendre la frame suivante (dort jusqu'a l'interruption) */
        if (read(fg, &frame, sizeof(frame)) != sizeof(frame))
            break;
        if (last && frame != last + 1)
            missed += frame - last - 1;
        last = frame;

        /* 2. Lire les encodeurs (delta depuis la derniere lecture) */
        int32_t dl = 0, dr = 0;
        read(fl, &dl, sizeof(dl));
        read(fr, &dr, sizeof(dr));
        pl -= dl * ENC_GAIN;               /* changer le signe si le sens est inverse */
        pr -= dr * ENC_GAIN;
        if (pl < 0) pl = 0;
        if (pl > H - PH) pl = H - PH;
        if (pr < 0) pr = 0;
        if (pr > H - PH) pr = H - PH;

        /* 3. Deplacer la balle */
        x += vx;
        y += vy;
        if (y < 0)     { y = 0;     vy = -vy; }
        if (y > H - B) { y = H - B; vy = -vy; }

        /* Raquettes : l'angle depend de l'endroit ou la balle touche */
        if (vx < 0 && overlap(x, y, B, B, PLX, pl, PW, PH)) {
            vx = -vx; x = PLX + PW;
            vy = ((y + B / 2) - (pl + PH / 2)) / 8;
            if (vy == 0) vy = 1;
        }
        if (vx > 0 && overlap(x, y, B, B, PRX, pr, PW, PH)) {
            vx = -vx; x = PRX - B;
            vy = ((y + B / 2) - (pr + PH / 2)) / 8;
            if (vy == 0) vy = -1;
        }

        /* Briques : une seule par frame */
        int left = 0;
        for (int i = 0; i < NB_BRICKS; i++) {
            if (!alive[i]) continue;
            if (overlap(x, y, B, B, bx_[i], by_[i], BW, BH)) {
                alive[i] = 0;
                int ox = (x + B < bx_[i] + BW ? x + B : bx_[i] + BW) - (x > bx_[i] ? x : bx_[i]);
                int oy = (y + B < by_[i] + BH ? y + B : by_[i] + BH) - (y > by_[i] ? y : by_[i]);
                if (ox < oy) vx = -vx; else vy = -vy;
                break;
            }
        }
        for (int i = 0; i < NB_BRICKS; i++) left += alive[i];
        if (left == 0) reset_bricks();

        /* Balle sortie : point pour l'adversaire, nouvelle balle */
        if (x + B < 0 || x > W) {
            if (x > W) score_l++; else score_r++;
            int serve = (x > W) ? 7 : -7;     /* la balle repart vers celui qui a perdu */
            x = W / 2 - B / 2; y = H / 2;
            vx = serve; vy = (rand() % 7) - 3; if (vy == 0) vy = 2;
            if (score_l >= WIN || score_r >= WIN) {
                printf("Victoire du joueur %s !\n", score_l >= WIN ? "gauche" : "droit");
                score_l = score_r = 0;
                reset_bricks();
            }
        }

        /* 4. Construire l'image des sprites */
        sprite(S_BALL, x, y, B, B, 0xFFFFFF);
        sprite(S_PAD_L, PLX, pl, PW, PH, 0xFF4040);
        sprite(S_PAD_R, PRX, pr, PW, PH, 0x4080FF);
        for (int i = 0; i < NB_BRICKS; i++) {
            if (alive[i]) sprite(S_BRICK + i, bx_[i], by_[i], BW, BH, (i % 2) ? 0xFFC000 : 0x40FF40);
            else          hide(S_BRICK + i);
        }
        for (int i = 0; i < WIN; i++) {
            if (i < score_l) sprite(S_SCORE_L + i, 20 + i * 25, 10, 15, 15, 0xFF4040);
            else             hide(S_SCORE_L + i);
            if (i < score_r) sprite(S_SCORE_R + i, W - 35 - i * 25, 10, 15, 15, 0x4080FF);
            else             hide(S_SCORE_R + i);
        }

        /* 5. Ecrire tous les sprites en une fois, puis COMMIT (applique au blanking) */
        pwrite(fg, spr, sizeof(spr), 0x000);
        pwrite(fg, &one, 4, 0x408);
    }

    /* Ecran vide en quittant */
    memset(spr, 0, sizeof(spr));
    pwrite(fg, spr, sizeof(spr), 0x000);
    pwrite(fg, &one, 4, 0x408);
    printf("Fin. Frames manquees : %u\n", missed);
    return 0;
}
