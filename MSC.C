/*
 * MSC.C - Fonctions du DOS que Microsoft C ne donne pas (voir MSC.H)
 *
 * Repris de CODE.
 */

#include "ed.h"

/* Rend -1, ou la taille du plus grand bloc libre si la memoire manque */
int allocmem(unsigned size, unsigned *seg)
{
    unsigned s;

    if (_dos_allocmem(size, &s) == 0) {
        *seg = s;
        return -1;
    }
    return (int)s;
}

int findfirst(char *path, struct find_t *f, int attrib)
{
    _doserrno = _dos_findfirst(path, attrib, f);
    return _doserrno ? -1 : 0;
}

int findnext(struct find_t *f)
{
    _doserrno = _dos_findnext(f);
    return _doserrno ? -1 : 0;
}

/* Lecteur courant, 0 : A: */
int getdisk(void)
{
    unsigned d;

    _dos_getdrive(&d);
    return (int)d - 1;
}

/* Change de lecteur ; rend le nombre de lecteurs */
int setdisk(int d)
{
    unsigned n;

    _dos_setdrive(d + 1, &n);
    return (int)n;
}

/* Repertoire en cours d'un lecteur (0 : le courant, 1 : A:), sans X:\ */
int getcurdir(int drive, char *dir)
{
    union REGS r;
    struct SREGS s;
    char far *p = dir;

    segread(&s);
    s.ds = FP_SEG(p);
    r.h.ah = 0x47;
    r.h.dl = (unsigned char)drive;
    r.x.si = FP_OFF(p);
    int86x(0x21, &r, &r, &s);
    return r.x.cflag ? -1 : 0;
}

/* Test de Ctrl+C par le DOS a chaque appel (BREAK=ON) */
int getcbrk(void)
{
    union REGS r;

    r.x.ax = 0x3300;
    int86(0x21, &r, &r);
    return r.h.dl;
}

void setcbrk(int on)
{
    union REGS r;

    r.x.ax = 0x3301;
    r.h.dl = (unsigned char)on;
    int86(0x21, &r, &r);
}

static int (*on_break)(void);

static void interrupt far int23(void)
{
    if (!on_break()) exit(1);           /* sinon, le DOS continue */
}

/* f est appelee a chaque Ctrl+C ; si elle rend 1, on continue */
void ctrlbrk(int (*f)(void))
{
    on_break = f;
    setvect(0x23, int23);
}
