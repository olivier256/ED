#!/bin/sh
# Banc d'essai Linux d'ED : compile les vrais sources (repertoire parent)
# avec des bouchons pour le BIOS, le DOS et la bibliotheque C du DOS
# (stub/, host.c ; MSC.H et MSC.C sont remplaces).
#   ./build.sh                        construit ./edhost
#   ./edhost DISQUE SCENARIO CAPTURES [fichier]
#       DISQUE   : repertoire contenant C/, D/... (C:\WORK = DISQUE/C/WORK)
#       SCENARIO : touches a jouer (voir scenarios/ et host.c)
#       CAPTURES : repertoire ou ecrire les ecrans (.bin)
#   python3 snap.py CAPTURES/*.bin    convertit les captures en PNG
set -e
cd "$(dirname "$0")"
rm -rf src && mkdir src
for f in ../*.C ../*.H; do
    b=$(basename "$f" | tr A-Z a-z)
    tr -d '\r\032' < "$f" > "src/$b"
done
cp stub/msc_host.h src/msc.h            # MSC.H, MSC.C : simules par host.c
rm -f src/msc.c
python3 - <<'PY'
s=open('src/kbd.c').read()
i=s.index('void kbd_idle(void)\n{')
j=s.index('\n}\n',i)+3
s=s[:i]+'void host_idle(void);\nvoid kbd_idle(void)\n{\n    host_idle();\n}\n'+s[j:]
open('src/kbd.c','w').write(s)
s=open('src/fio.c').read()
s=s.replace('#include "ed.h"','#include "ed.h"\n#include "hostfs.h"',1)
open('src/fio.c','w').write(s)
PY
CF="-g -O0 -std=gnu99 -w -Istub -Isrc -fno-strict-aliasing"
gcc $CF -Dmain=ed_main -c src/ed.c -o src/ed.o
for m in buf lay scr kbd fio dlg mnu fdl; do gcc $CF -c src/$m.c -o src/$m.o; done
gcc $CF -c host.c -o src/host.o
gcc $CF -o edhost src/*.o
echo "edhost construit"
