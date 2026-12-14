#include <stdio.h>
int host_open(const char *p, int f, ...);
int host_remove(const char *p);
int host_rename(const char *a, const char *b);
#define open host_open
#define remove host_remove
#define rename host_rename
#ifndef S_IREAD
#define S_IREAD 0400
#define S_IWRITE 0200
#endif
