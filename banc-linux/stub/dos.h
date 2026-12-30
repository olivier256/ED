/* Bouchons Turbo C pour le banc d'essai Linux */
#ifndef HOST_DOS_H
#define HOST_DOS_H
#include <stdint.h>
#define far
#define near
struct WORDREGS { unsigned short ax, bx, cx, dx, si, di, cflag, flags; };
struct BYTEREGS { unsigned char al, ah, bl, bh, cl, ch, dl, dh; };
union REGS { struct WORDREGS x; struct BYTEREGS h; };
struct SREGS { unsigned short es, cs, ss, ds; };
int int86(int n, union REGS *i, union REGS *o);
int int86x(int n, union REGS *i, union REGS *o, struct SREGS *s);
void segread(struct SREGS *s);
void *host_fp(unsigned seg, unsigned off);
#define MK_FP(s, o) host_fp((unsigned)(s), (unsigned)(o))
int allocmem(unsigned size, unsigned *seg);
int freemem(unsigned seg);
extern unsigned _psp;
extern int _doserrno;
#define _DS 0xD5
void harderr(int (*f)());
void hardresume(int r);
void ctrlbrk(int (*f)(void));
int getcbrk(void);
void outportb(int port, unsigned char v);
unsigned char inportb(int port);
void disable(void);
void enable(void);
int setcbrk(int v);
#endif
