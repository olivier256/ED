/*
 * MSC.H - Fonctions du DOS que Microsoft C ne donne pas sous ce nom
 *
 * ED a d'abord ete ecrit pour Turbo C 2.0. Les fonctions de Turbo C dont
 * il se sert sont refaites ici, ou dans MSC.C, avec celles de Microsoft C
 * 6.0. Repris de CODE.
 */

#ifndef MSC_H
#define MSC_H

#include <conio.h>
#include <direct.h>
#include <memory.h>
#include <stdlib.h>

#define MK_FP(seg, off) ((void far *)(((unsigned long)(unsigned)(seg) << 16) | \
                                      (unsigned)(off)))

#define enable()        _enable()
#define disable()       _disable()
#define inportb(p)      inp(p)
#define outportb(p, v)  outp(p, v)
#define setvect(n, f)   _dos_setvect(n, f)
#define freemem(s)      _dos_freemem(s)
#define harderr(f)      _harderr((void (far *)())(f))
#define hardresume(r)   _hardresume(r)

#define FA_HIDDEN _A_HIDDEN
#define FA_SYSTEM _A_SYSTEM
#define FA_DIREC  _A_SUBDIR

/* Recherche de fichiers : 0 si on en a trouve un */
#define ffblk     find_t
#define ff_attrib attrib
#define ff_name   name
int   findfirst(char *path, struct find_t *f, int attrib);
int   findnext(struct find_t *f);

int   allocmem(unsigned size, unsigned *seg);
int   getdisk(void);
int   setdisk(int d);
int   getcurdir(int drive, char *dir);
int   getcbrk(void);
void  setcbrk(int on);
void  ctrlbrk(int (*f)(void));

#endif
