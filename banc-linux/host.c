/* Banc d'essai Linux : BIOS, DOS et disque simules, clavier scripte */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <fnmatch.h>
#include "stub/dos.h"
#include "stub/dir.h"

unsigned _psp = 0x1000;
int _doserrno = 0;

static unsigned char ivt[4096];
static unsigned char bios[256];
static unsigned short vram[80 * 50];
static int cur_r, cur_c, cur_shape = 0x0607;

/* ---- memoire DOS : blocs de 16 Ko */
#define NSEG 600
static struct { unsigned seg; unsigned char *p; } segs[NSEG];
static unsigned nextseg = 0x2000;

int allocmem(unsigned size, unsigned *seg)
{
    int i;
    for (i = 0; i < NSEG; i++)
        if (!segs[i].p) {
            segs[i].p = calloc(size, 16);
            segs[i].seg = nextseg;
            *seg = nextseg;
            nextseg += 0x400;
            return -1;
        }
    return 0;
}

int freemem(unsigned seg)
{
    int i;
    for (i = 0; i < NSEG; i++)
        if (segs[i].p && segs[i].seg == seg) {
            free(segs[i].p);
            segs[i].p = 0;
            return 0;
        }
    fprintf(stderr, "freemem: segment inconnu %x\n", seg);
    exit(9);
}

void *host_fp(unsigned seg, unsigned off)
{
    int i;
    if (seg == 0) return ivt + off;
    if (seg == 0x40) return bios + off;
    if (seg == 0xB800) return (unsigned char *)vram + off;
    for (i = 0; i < NSEG; i++)
        if (segs[i].p && seg >= segs[i].seg && seg < segs[i].seg + 0x400)
            return segs[i].p + (seg - segs[i].seg) * 16 + off;
    fprintf(stderr, "MK_FP(%x,%x) invalide\n", seg, off);
    exit(9);
}

void segread(struct SREGS *s) { memset(s, 0, sizeof(*s)); }
void outportb(int port, unsigned char v) { (void)port; (void)v; }
unsigned char inportb(int port) { (void)port; return 0; }
void disable(void) {}
void enable(void) {}
void harderr(int (*f)()) { (void)f; }
void hardresume(int r) { (void)r; }
void ctrlbrk(int (*f)(void)) { (void)f; }
int getcbrk(void) { return 0; }
int setcbrk(int v) { return v; }

/* ---- clavier scripte */
struct key { int asc, scan, shift; };
#define QN 512
static struct key q[QN];
static int qh = 0, qt = 0;
static int last_shift = 0;

static void sync_bios(void)
{
    /* tete != queue <=> touche en attente */
    bios[0x1A] = 0x1E; bios[0x1B] = 0;
    bios[0x1C] = (unsigned char)(qh == qt ? 0x1E : 0x20); bios[0x1D] = 0;
}

static void push(int asc, int scan, int shift)
{
    q[qt].asc = asc; q[qt].scan = scan; q[qt].shift = shift;
    qt = (qt + 1) % QN;
    sync_bios();
}

int int86(int n, union REGS *i, union REGS *o)
{
    union REGS r = *i;
    if (n == 0x16) {
        if (r.h.ah == 0x10 || r.h.ah == 0) {
            if (qh == qt) { fprintf(stderr, "lecture clavier sans touche\n"); exit(8); }
            r.h.al = (unsigned char)q[qh].asc;
            r.h.ah = (unsigned char)q[qh].scan;
            last_shift = q[qh].shift;
            qh = (qh + 1) % QN;
            sync_bios();
        } else if (r.h.ah == 0x12 || r.h.ah == 2) {
            r.h.al = (unsigned char)(last_shift | (bios[0x17] & 0x0C));
        }
    } else if (n == 0x10) {
        if (r.x.ax == 0x1A00) { r.h.al = 0x1A; r.h.bl = 8; }      /* VGA couleur */
        else if (r.x.ax == 0x0003) { bios[0x84] = 24; memset(vram, 0, sizeof vram); }
        else if (r.h.ah == 0x0F) { r.h.al = 3; r.h.ah = 80; }
        else if (r.h.ah == 0x03) { r.x.cx = 0x0607; }
        else if (r.h.ah == 0x02) { cur_r = r.h.dh; cur_c = r.h.dl; }
        else if (r.h.ah == 0x01) { cur_shape = r.x.cx; }
    } else if (n == 0x2F) {
        r.h.al = 0;
    } else if (n == 0x67) {
        r.h.ah = 0x80;
    }
    *o = r;
    return r.x.ax;
}

int int86x(int n, union REGS *i, union REGS *o, struct SREGS *s)
{
    (void)n;
    *o = *i;
    o->x.bx = 2;
    s->es = 0;
    return 0;
}

/* ---- script : une operation par ligne
 *   texte "abc"        touches tapees
 *   touche NOM         ENTER ESC TAB STAB BKSP UP DOWN LEFT RIGHT HOME END
 *                      PGUP PGDN DEL INS F1 F3 F10, CTRL+x, ALT+x, SHIFT+NOM
 *   alt                Alt appuye puis relache seul
 *   snap NOM           capture de l'ecran (quand ED attend une touche)
 */
static FILE *script;
static int alt_phase = 0;
static const char *snapdir = "snaps";

static int lscan(int c)
{
    static const char *row = "abcdefghijklmnopqrstuvwxyz";
    static const int sc[] = { 0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,
        0x32,0x31,0x18,0x19,0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,0x15,0x2C };
    const char *p = strchr(row, tolower(c));
    return p ? sc[p - row] : 0;
}

static void key_name(char *n)
{
    int shift = 0;
    if (!strncmp(n, "SHIFT+", 6)) { shift = 2; n += 6; }
    if (!strncmp(n, "CTRL+", 5) && strlen(n) == 6) { push(toupper(n[5]) & 0x1F, lscan(n[5]), shift); return; }
    if (!strncmp(n, "ALT+", 4) && strlen(n) == 5) { push(0, lscan(n[4]), shift); return; }
#define K(s, a, c) if (!strcmp(n, s)) { push(a, c, shift); return; }
    K("ENTER", 13, 0x1C) K("ESC", 27, 1) K("TAB", 9, 0x0F) K("STAB", 0, 0x0F)
    K("BKSP", 8, 0x0E) K("UP", 0xE0, 0x48) K("DOWN", 0xE0, 0x50) K("LEFT", 0xE0, 0x4B)
    K("RIGHT", 0xE0, 0x4D) K("HOME", 0xE0, 0x47) K("END", 0xE0, 0x4F) K("PGUP", 0xE0, 0x49)
    K("PGDN", 0xE0, 0x51) K("DEL", 0xE0, 0x53) K("INS", 0xE0, 0x52) K("F1", 0, 0x3B)
    K("F3", 0, 0x3D) K("F10", 0, 0x44) K("SPACE", ' ', 0x39) K("CTRL+HOME", 0xE0, 0x77)
    K("CTRL+END", 0xE0, 0x75) K("CMINUS", 31, 0x0C)
    fprintf(stderr, "touche inconnue : %s\n", n);
    exit(7);
}

static void snap(const char *name)
{
    char path[300];
    FILE *f;
    int vis = cur_r < 25;
    snprintf(path, sizeof path, "%s/%s.bin", snapdir, name);
    f = fopen(path, "wb");
    int rows = bios[0x84] + 1;
    vis = cur_r < rows;
    fwrite(vram, 2, 80 * rows, f);
    fputc(cur_r, f); fputc(cur_c, f); fputc(vis && cur_shape < 0x2000, f);
    fputc(cur_shape == 0x0607 ? 1 : 0, f);
    fclose(f);
}

void host_idle(void)
{
    char line[512], *p, *e;
    unsigned short *t = (unsigned short *)(bios + 0x6C);
    (*t)++;
    if (alt_phase) { bios[0x17] &= ~0x08; alt_phase = 0; return; }
    while (fgets(line, sizeof line, script)) {
        line[strcspn(line, "\r\n")] = 0;
        p = line;
        while (*p == ' ') p++;
        if (!*p || *p == '#') continue;
        if (!strncmp(p, "snap ", 5)) { snap(p + 5); continue; }
        if (!strcmp(p, "alt")) { bios[0x17] |= 0x08; alt_phase = 1; return; }
        if (!strcmp(p, "altdown")) { bios[0x17] |= 0x08; return; }
        if (!strcmp(p, "altup")) { bios[0x17] &= ~0x08; return; }
        if (!strncmp(p, "texte ", 6)) {
            p = strchr(p, '"') + 1;
            e = strrchr(p, '"');
            for (; p < e; p++) push((unsigned char)*p, lscan(*p), 0);
            return;
        }
        if (!strncmp(p, "touche ", 7)) {
            p += 7;
            for (;;) {
                e = strchr(p, ' ');
                if (e) *e = 0;
                key_name(p);
                if (!e) break;
                p = e + 1;
            }
            return;
        }
        fprintf(stderr, "ligne de script inconnue : %s\n", p);
        exit(7);
    }
    snap("zz_fin");
    exit(0);
}

/* ---- disque : C: -> racine/C, D: -> racine/D ; A: n'est pas pret */
static char root[256];
static int curdisk = 2;
struct hent { char name[13]; int dir; long size; };
static struct hent hl[512];
static int hn, hi;

static int host_path(const char *dos, char *out)
{
    char t[300];
    int d = curdisk;
    const char *s = dos;
    if (s[0] && s[1] == ':') { d = toupper(s[0]) - 'A'; s += 2; }
    if (s[0] == '\\') snprintf(t, sizeof t, "%s", s + 1);
    else if (d == 2) snprintf(t, sizeof t, "WORK\\%s", s);
    else snprintf(t, sizeof t, "%s", s);
    snprintf(out, 512, "%s/%c/%s", root, 'A' + d, t);
    for (char *p = out; *p; p++) if (*p == '\\') *p = '/';
    return d;
}

static void fill(struct ffblk *f)
{
    strcpy(f->ff_name, hl[hi].name);
    f->ff_attrib = hl[hi].dir ? FA_DIREC : FA_ARCH;
    f->ff_fsize = hl[hi].size;
    hi++;
}

int findfirst(const char *path, struct ffblk *f, int attrib)
{
    char hp[512], dir[512], pat[64];
    char *sl;
    DIR *D;
    struct dirent *de;
    struct stat st;
    int d = host_path(path, hp);
    hn = hi = 0;
    if (d == 0) { _doserrno = 21; return -1; }
    sl = strrchr(hp, '/');
    *sl = 0;
    strcpy(dir, hp);
    strcpy(pat, sl + 1);
    D = opendir(dir);
    if (!D) { _doserrno = 3; return -1; }
    if ((attrib & FA_DIREC) && strchr(pat, '*') && strlen(dir) > strlen(root) + 3) {
        strcpy(hl[hn].name, "."); hl[hn++].dir = 1;
        strcpy(hl[hn].name, ".."); hl[hn++].dir = 1;
    }
    while ((de = readdir(D))) {
        char nm[300], full[1024];
        if (de->d_name[0] == '.') continue;
        snprintf(nm, sizeof nm, "%s", de->d_name);
        for (char *p = nm; *p; p++) *p = toupper(*p);
        if (strlen(nm) > 12) continue;
        if (!(strcmp(pat, "*.*") == 0 || fnmatch(pat, nm, 0) == 0)) continue;
        snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
        stat(full, &st);
        if (S_ISDIR(st.st_mode) && !(attrib & FA_DIREC)) continue;
        strcpy(hl[hn].name, nm);
        hl[hn].dir = S_ISDIR(st.st_mode);
        hl[hn].size = st.st_size;
        hn++;
    }
    closedir(D);
    if (hn == 0) { _doserrno = strchr(pat, '*') || strchr(pat, '?') ? 18 : 2; return -1; }
    fill(f);
    return 0;
}

int findnext(struct ffblk *f)
{
    if (hi >= hn) { _doserrno = 18; return -1; }
    fill(f);
    return 0;
}

int getdisk(void) { return curdisk; }
int setdisk(int d) { if (d == 0 || d == 2 || d == 3) curdisk = d; return 5; }
int getcurdir(int drive, char *dir) { (void)drive; dir[0] = 0; return 0; }
char *host_getcwd(char *buf, int n) { snprintf(buf, n, "C:\\WORK"); return buf; }

int host_open(const char *p, int fl, ...)
{
    char hp[512];
    va_list ap;
    int mode = 0644;
    if (host_path(p, hp) == 0) return -1;
    va_start(ap, fl);
    if (fl & O_CREAT) mode = va_arg(ap, int) | 0644;
    va_end(ap);
    return open(hp, fl, mode);
}

int host_remove(const char *p)
{
    char hp[512];
    host_path(p, hp);
    return unlink(hp);
}

int host_rename(const char *a, const char *b)
{
    char ha[512], hb[512];
    host_path(a, ha);
    host_path(b, hb);
    return rename(ha, hb);
}

int ed_main(int argc, char *argv[]);

int main(int argc, char *argv[])
{
    /* host ROOT SCRIPT SNAPDIR [args ED...] */
    if (argc < 4) { fprintf(stderr, "usage\n"); return 1; }
    snprintf(root, sizeof root, "%s", argv[1]);
    script = fopen(argv[2], "r");
    snapdir = argv[3];
    bios[0x96] = 0x10;
    bios[0x84] = 24;
    sync_bios();
    argv[3] = "ED";
    return ed_main(argc - 3, argv + 3);
}
