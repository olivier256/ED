/*
 * SCR.C - Ecran en ecriture directe dans la memoire video
 *
 * On compose l'image dans scr_sh (copie de travail en memoire
 * proche), puis scr_flush() n'ecrit en memoire video que les
 * cellules qui ont change depuis la derniere fois (scr_on).
 * Le BIOS (INT 10h) ne sert qu'a lire le mode et a placer ou
 * dessiner le curseur.
 */

#include <dos.h>
#include "ed.h"

cell_t scr_sh[SCOLS * MAXROWS];         /* image en preparation */
int scr_h = 25;                         /* rangees de l'ecran (zoom) */

static cell_t far *scr_on = 0;          /* image deja a l'ecran (bloc DOS) */
static cell_t far *vram;
static int cur_r = -1, cur_c = -1, cur_ins = -1;
static unsigned orig_shape;

static void bios(unsigned ax, unsigned bx)
{
    union REGS r;

    r.x.ax = ax;
    r.x.bx = bx;
    int86(0x10, &r, &r);
}

/* Une carte VGA en couleurs ? Sans elle, 25 lignes seulement */
int scr_vga(void)
{
    static int vga = -1;
    union REGS r;

    if (vga < 0) {
        r.x.ax = 0x1A00;
        int86(0x10, &r, &r);
        vga = r.h.al == 0x1A && r.h.bl == 8;
    }
    return vga;
}

static void crtc(int reg, int v)
{
    outportb(0x3D4, reg);
    outportb(0x3D5, v);
}

/*
 * Passe a une image de 480 points, comme le mode graphique 640x480, au lieu
 * des 400 du mode texte : n rangees de h points. Le BIOS ne sait pas le
 * faire, on regle la carte VGA. (Repris de CODE.)
 */
static void points480(int n, int h)
{
    int e = n * h - 1;                  /* derniere ligne de points */

    disable();
    crtc(0x11, 0x0C);                   /* deverrouille les registres 0 a 7 */
    crtc(0x06, 0x0B);                   /* 525 lignes en tout */
    crtc(0x10, 0xEA);                   /* synchronisation */
    crtc(0x15, 0xE7);                   /* extinction : debut, fin */
    crtc(0x16, 0x04);
    crtc(0x07, 0x3C | ((e >> 7) & 0x02) | ((e >> 3) & 0x40));
    crtc(0x12, e & 0xFF);               /* fin de l'image */
    outportb(0x3C2, (inportb(0x3CC) & 0x0D) | 0xE2);
    enable();
}

/*
 * Met le mode texte 80 x n, ecran efface. DISPLAY.SYS fournit alors les
 * polices de la page de codes active.
 *   25 : 9x16, 400 points    28 : 9x14, 400 points    50 : 9x8, 400 points
 *   30 : 9x16, 480 points    34 : 9x14, 480 points
 */
static void text(int n)
{
    union REGS r;

    if (scr_vga()) bios(0x1202, 0x30);  /* 400 points */
    bios(0x0003, 0);
    if (n == 28 || n == 34) bios(0x1111, 0);
    if (n == 50) bios(0x1112, 0);
    if (n == 30) points480(30, 16);
    if (n == 34) points480(34, 14);
    if (n != 25) {                      /* le BIOS doit le savoir */
        *(unsigned char far *)MK_FP(0x40, 0x84) = (unsigned char)(n - 1);
        *(unsigned short far *)MK_FP(0x40, 0x4C) = n * SCOLS * 2;
    }
    r.h.ah = 0x03;
    r.h.bh = 0;
    int86(0x10, &r, &r);
    orig_shape = r.x.cx;
}

/*
 * Mode texte de scr_h rangees, 80 colonnes. Si l'ecran n'y est pas deja
 * (40 colonnes, autre hauteur, graphique), change de mode. Sans carte VGA
 * en couleurs, ou en monochrome : 25 rangees.
 * Rend 0 si la memoire manque (image deja a l'ecran : bloc DOS).
 */
int scr_init(void)
{
    union REGS r;
    unsigned off, rows, seg;
    int mode, i;

    if (!scr_on) {
        if (allocmem(SCOLS * MAXROWS / 8, &seg) != -1) return 0;
        scr_on = (cell_t far *)MK_FP(seg, 0);
    }
    r.h.ah = 0x0F;
    int86(0x10, &r, &r);
    mode = r.h.al & 0x7F;
    if (mode == 7 || !scr_vga()) scr_h = 25;
    rows = *(unsigned char far *)MK_FP(0x40, 0x84);   /* 0 avant l'EGA */
    if (mode != 7 && ((mode != 3 && mode != 2) || r.h.ah != SCOLS ||
                      (rows != 0 && rows != (unsigned)SROWS - 1) ||
                      (rows == 0 && SROWS != 25))) {
        text(SROWS);
        mode = 3;
    }
    off = *(unsigned short far *)MK_FP(0x40, 0x4E);   /* page active */
    vram = (cell_t far *)MK_FP(mode == 7 ? 0xB000 : 0xB800, off);

    r.h.ah = 0x03;
    r.h.bh = 0;
    int86(0x10, &r, &r);
    orig_shape = r.x.cx;
    if (orig_shape & 0x2000)            /* curseur cache au lancement */
        orig_shape = (mode == 7) ? 0x0B0C : 0x0607;

    for (i = 0; i < SCOLS * SROWS; i++) {
        scr_sh[i] = (A_TEXT << 8) | ' ';
        scr_on[i] = 0;                  /* force le premier affichage */
    }
    cur_r = cur_c = cur_ins = -1;
    return 1;
}

/* Change le nombre de rangees ; il faut ensuite tout recomposer */
void scr_lines(int n)
{
    scr_h = n;
    scr_init();
}

void scr_flush(void)
{
    register unsigned i;
    unsigned n = SCOLS * SROWS;
    cell_t *s = scr_sh;
    cell_t far *o = scr_on;
    cell_t far *v = vram;

    for (i = 0; i < n; i++)
        if (s[i] != o[i]) {
            o[i] = s[i];
            v[i] = s[i];
        }
}

/* row = SROWS : curseur cache (hors de l'ecran) */
void scr_cursor(int row, int col)
{
    union REGS r;

    if (row == cur_r && col == cur_c)
        return;
    cur_r = row;
    cur_c = col;
    r.h.ah = 0x02;
    r.h.bh = 0;
    r.h.dh = (unsigned char)row;
    r.h.dl = (unsigned char)col;
    int86(0x10, &r, &r);
}

/* Insertion : forme d'origine (souligne) ; remplacement : pave */
void scr_shape(int insert)
{
    union REGS r;

    if (insert == cur_ins)
        return;
    cur_ins = insert;
    r.h.ah = 0x01;
    r.x.cx = insert ? orig_shape : (orig_shape & 0x00FF);
    int86(0x10, &r, &r);
}

void scr_puts(int row, int col, char *s, int attr)
{
    cell_t *d = scr_sh + row * SCOLS + col;

    while (*s && col < SCOLS) {
        *d++ = (cell_t)((attr << 8) | (unsigned char)*s++);
        col++;
    }
}

void scr_fill(int row, int col, int n, int ch, int attr)
{
    cell_t *d = scr_sh + row * SCOLS + col;
    cell_t v = (cell_t)((attr << 8) | (unsigned char)ch);

    while (n-- > 0 && col++ < SCOLS)
        *d++ = v;
}

/* Change l'attribut de n cellules sans toucher aux caracteres */
void scr_attr(int row, int col, int n, int attr)
{
    cell_t *d = scr_sh + row * SCOLS + col;

    while (n-- > 0 && col++ < SCOLS) {
        *d = (cell_t)((*d & 0x00FF) | ((cell_t)attr << 8));
        d++;
    }
}

/* Ombre facon EDIT d'un rectangle : deux colonnes a droite, une rangee
   en dessous, decalees d'une rangee et de deux colonnes */
void scr_shadow(int r0, int c0, int h, int w)
{
    int r;

    for (r = r0 + 1; r <= r0 + h && r < SROWS; r++)
        scr_attr(r, c0 + w, 2, A_DSHAD);
    if (r0 + h < SROWS)
        scr_attr(r0 + h, c0 + 2, w, A_DSHAD);
}

/* Rectangle encadre d'un trait simple, interieur vide */
void scr_box(int r0, int c0, int h, int w, int attr)
{
    int r;

    for (r = r0; r < r0 + h; r++)
        scr_fill(r, c0, w, ' ', attr);
    scr_fill(r0, c0, w, 0xC4, attr);
    scr_fill(r0 + h - 1, c0, w, 0xC4, attr);
    for (r = r0 + 1; r < r0 + h - 1; r++) {
        scr_fill(r, c0, 1, 0xB3, attr);
        scr_fill(r, c0 + w - 1, 1, 0xB3, attr);
    }
    scr_fill(r0, c0, 1, 0xDA, attr);
    scr_fill(r0, c0 + w - 1, 1, 0xBF, attr);
    scr_fill(r0 + h - 1, c0, 1, 0xC0, attr);
    scr_fill(r0 + h - 1, c0 + w - 1, 1, 0xD9, attr);
}

/*
 * Libelle avec lettre d'acces : le caractere qui suit '&' est la
 * lettre d'acces, dessinee avec l'attribut hot (0 : comme le reste).
 */
void scr_hot(int row, int col, char *s, int attr, int hot)
{
    cell_t *d = scr_sh + row * SCOLS + col;
    int a;

    while (*s && col < SCOLS) {
        a = attr;
        if (*s == '&' && s[1]) {
            s++;
            if (hot) a = hot;
        }
        *d++ = (cell_t)((a << 8) | (unsigned char)*s++);
        col++;
    }
}

void scr_done(void)
{
    union REGS r;
    int i;

    if (SROWS != 25) {                  /* le DOS retrouve ses 25 lignes */
        text(25);
        scr_h = 25;
    }
    for (i = 0; i < SROWS; i++)
        scr_fill(i, 0, SCOLS, ' ', 0x07);  /* ecran DOS normal */
    scr_flush();
    cur_r = -1;
    scr_cursor(0, 0);
    r.h.ah = 0x01;
    r.x.cx = orig_shape;
    int86(0x10, &r, &r);
}
