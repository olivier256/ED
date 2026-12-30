/* Banc d'essai Linux : remplace MSC.H. Les fonctions de Turbo C que MSC.C
   refait pour Microsoft C sont deja simulees par host.c (stub/dos.h, dir.h). */
#ifndef MSC_H
#define MSC_H
#include <stdlib.h>
#include <string.h>
#include "dir.h"
#define _fmemcpy memcpy
#endif
