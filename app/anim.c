/* SPDX-License-Identifier: GPL-3.0-only */
/* Le demarrage pixel-art et l'ecran de veille (anim.h). Le logo : "GM-1" dans la police 5 x 7 des afficheurs a
 * caracteres, chaque point de la police devenu un gros point de 3 x 3 sur un pas de 4 (91 x 27 points de la grille).
 * Au demarrage, ses gros points apparaissent de gauche a droite avec un peu de desordre, chacun d'abord comme un
 * point seul qui grossit (un LCD qui chauffe), puis "GENERAL MIDI" s'ecrit lettre a lettre dessous. En veille, le
 * logo derive tres lentement (un point par seconde au plus) et une onde pointillee ondule en bas ; la remanence du
 * LCD virtuel laisse de courtes trainees. */
#include "anim.h"
#include "lcdv.h"

#define CELL 4                           /* le pas d'un gros point */
#define LOGO_COLS 23                     /* 4 caracteres de 5 colonnes, 1 d'espace entre eux */
#define LOGO_ROWS 7
#define LOGO_W (LOGO_COLS * CELL - 1)    /* 91 */
#define LOGO_H (LOGO_ROWS * CELL - 1)    /* 27 */
#define BOOT_X ((LCDV_W - LOGO_W) / 2)
#define BOOT_Y 36
#define SWEEP_MS 1000u                   /* le balayage de gauche a droite */
#define SCATTER_MS 250u                  /* le desordre de chaque gros point */
#define GROW_MS 120u                     /* un point seul, une croix, puis le gros point */
#define TAG "GENERAL MIDI"
#define TAG_T0 1150u                     /* "GENERAL MIDI" lettre a lettre, une toutes les 20 ms */
#define TAG_STEP 20u

/* les glyphes 5 x 7 (bit 4 = colonne de gauche), comme la police FONT5 de lcdv */
static const uint8_t LOGO[4][LOGO_ROWS] = {
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F},     /* G */
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11},     /* M */
    {0x00, 0x00, 0x00, 0x0E, 0x00, 0x00, 0x00},     /* - (court : "GM-1", pas "GM--1") */
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},     /* 1 */
};

static int logo_on(int cx, int cy)       /* le gros point (colonne cx 0..22, ligne cy 0..6) est-il dans le logo ? */
{
    int g = cx / 6, c = cx % 6;
    return c < 5 && (LOGO[g][cy] >> (4 - c) & 1);
}

/* l'instant ou un gros point commence a paraitre : de gauche a droite, avec un desordre fixe */
static uint32_t cell_t0(int cx, int cy)
{
    uint32_t h = ((uint32_t)cx * 73u + (uint32_t)cy * 151u + 7u) * 2654435761u;
    return (uint32_t)cx * SWEEP_MS / (LOGO_COLS - 1) + (h >> 16) % SCATTER_MS;
}

/* un gros point : age < 0 rien, puis un point seul, une croix, le carre plein */
static void cell(int x, int y, int32_t age)
{
    if (age < 0)
        return;
    lcdv_px(x + 1, y + 1, 1);
    if (age < (int32_t)GROW_MS / 3)
        return;
    lcdv_px(x + 1, y, 1);
    lcdv_px(x, y + 1, 1);
    lcdv_px(x + 2, y + 1, 1);
    lcdv_px(x + 1, y + 2, 1);
    if (age < 2 * (int32_t)GROW_MS / 3)
        return;
    lcdv_px(x, y, 1);
    lcdv_px(x + 2, y, 1);
    lcdv_px(x, y + 2, 1);
    lcdv_px(x + 2, y + 2, 1);
}

/* le logo en (x, y) ; t : l'instant du demarrage (au-dela de la fin : tout) */
static void logo(int x, int y, uint32_t t)
{
    for (int cy = 0; cy < LOGO_ROWS; cy++)
        for (int cx = 0; cx < LOGO_COLS; cx++)
            if (logo_on(cx, cy))
                cell(x + cx * CELL, y + cy * CELL, (int32_t)t - (int32_t)cell_t0(cx, cy));
}

void anim_boot_draw(uint32_t t_ms)
{
    char tag[sizeof TAG];
    uint32_t n = 0;
    if (t_ms > ANIM_BOOT_MS)
        t_ms = ANIM_BOOT_MS;
    logo(BOOT_X, BOOT_Y, t_ms);
    if (t_ms >= TAG_T0)                      /* "GENERAL MIDI", lettre a lettre */
        n = (t_ms - TAG_T0) / TAG_STEP + 1u;
    for (uint32_t i = 0; i < sizeof TAG; i++)
        tag[i] = i < n && i < sizeof TAG - 1u ? TAG[i] : 0;
    lcdv_text3((LCDV_W - 4 * ((int)sizeof TAG - 1) + 1) / 2, BOOT_Y + LOGO_H + 8, tag, 0);
    if (t_ms >= TAG_T0) {                    /* un filet qui s'etend du milieu sous le logo */
        uint32_t w = (t_ms - TAG_T0) * (uint32_t)LOGO_W / (ANIM_BOOT_MS - 100u - TAG_T0);
        if (w > (uint32_t)LOGO_W)
            w = (uint32_t)LOGO_W;
        lcdv_rect(LCDV_W / 2 - (int)w / 2, BOOT_Y + LOGO_H + 4, (int)w | 1, 1, 1);
    }
}

int anim_boot_done(uint32_t t_ms) { return t_ms >= ANIM_BOOT_MS; }

/* sinus sur 256 pas, -127..127 (un quart d'onde en table) */
static const uint8_t SIN_Q[65] = {
    0,   3,   6,   9,   12,  16,  19,  22,  25,  28,  31,  34,  37,  40,  43,  46,  49,  51,  54,  57,  60,  63,
    65,  68,  71,  73,  76,  78,  81,  83,  85,  88,  90,  92,  94,  96,  98,  100, 102, 104, 106, 107, 109, 111,
    112, 113, 115, 116, 117, 118, 120, 121, 122, 122, 123, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127,
};

static int sin8(uint32_t p)
{
    uint32_t q = p & 63u;
    switch (p >> 6 & 3u) {
    case 0: return SIN_Q[q];
    case 1: return SIN_Q[64u - q];
    case 2: return -(int)SIN_Q[q];
    default: return -(int)SIN_Q[64u - q];
    }
}

/* Veille. Le logo suit une courbe de Lissajous lente (periodes de 80 s et 123 s : un point par seconde au plus),
 * dans le haut de l'ecran ; l'onde, un point sur deux, a +- WAVE_A points autour de la ligne WAVE_Y, glisse d'un
 * point et quart par image a 10 images/s et respire lentement. */
#define DRIFT_X 13
#define DRIFT_Y 20
#define WAVE_Y 101
#define WAVE_A 6

void anim_sleep_draw(uint32_t t_ms)
{
    int lx = BOOT_X + sin8(t_ms / 312u) * DRIFT_X / 127,      /* 256 pas x 312 ms : 80 s */
        ly = 6 + DRIFT_Y + sin8(t_ms / 480u + 64u) * DRIFT_Y / 127,   /* 123 s, en commencant en haut */
        a = WAVE_A - 2 + sin8(t_ms / 90u) * 2 / 127;          /* l'amplitude respire (23 s) */
    logo(lx, ly, ANIM_BOOT_MS);
    for (int x = 1; x < LCDV_W - 1; x += 2) {
        int y = WAVE_Y - sin8((uint32_t)x * 3u + t_ms / 20u) * a / 127;
        lcdv_px(x, y, 1);
    }
}

/* une activite "dans le futur" (now lu juste avant qu'elle soit posee) compte comme recente */
int veille_active(uint32_t now_ms, uint32_t last_activity_ms)
{
    int32_t d = (int32_t)(now_ms - last_activity_ms);
    return d >= (int32_t)VEILLE_MS;
}

int veille_pkt_wakes(uint32_t pkt)
{
    uint32_t cin = pkt & 0x0Fu, st = pkt >> 8 & 0xFFu;
    if (cin >= 0x8u && cin <= 0xEu)          /* messages de canal */
        return 1;
    if (cin == 0x4u || cin == 0x6u || cin == 0x7u)   /* SysEx : debut ou suite, fin sur 2 ou 3 octets */
        return 1;
    if (cin == 0x5u)                         /* un octet : fin de SysEx (F7) ; pas un systeme commun (F6, F1...) */
        return st == 0xF7u;
    return cin == 0xFu && (st == 0xF0u || st == 0xF7u);   /* un octet seul de SysEx (CIN F) */
}
