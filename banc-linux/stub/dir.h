#ifndef HOST_DIR_H
#define HOST_DIR_H
struct ffblk { char ff_reserved[21]; char ff_attrib; unsigned ff_ftime, ff_fdate; long ff_fsize; char ff_name[13]; };
#define FA_RDONLY 0x01
#define FA_HIDDEN 0x02
#define FA_SYSTEM 0x04
#define FA_LABEL  0x08
#define FA_DIREC  0x10
#define FA_ARCH   0x20
int findfirst(const char *path, struct ffblk *f, int attrib);
int findnext(struct ffblk *f);
int getdisk(void);
int setdisk(int d);
int getcurdir(int drive, char *dir);
char *host_getcwd(char *buf, int n);
#define getcwd host_getcwd
#endif
