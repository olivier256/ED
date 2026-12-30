/*
 * FDL.C - Boites "Ouvrir" et "Enregistrer sous", facon EDIT
 *
 * Ouvrir : nom du fichier (ou filtre, *.* au depart), repertoire en
 * cours, liste des fichiers en colonnes et liste "Rep./Lecteur"
 * (.., sous-repertoires, puis lecteurs [-A-], [-B-]...).
 * Enregistrer sous : la meme chose sans la liste des fichiers.
 *
 *   - Choisir un fichier dans la liste recopie son nom dans le champ.
 *   - Entree sur un repertoire ou un lecteur : on y va.
 *   - Un nom avec * ou ? devient le filtre de la liste.
 *   - Un nom de repertoire (ou un chemin qui finit par \) : on y va.
 *   - Sinon, le nom (relatif au repertoire affiche, ou complet) est
 *     le fichier choisi : fdl_open() et fdl_saveas() le rendent sous
 *     forme de chemin complet, en majuscules.
 *
 * Le repertoire courant du DOS n'est jamais change : le repertoire
 * affiche (fd_dir) est garde ici d'une boite a l'autre. Un lecteur
 * absent ou illisible (disquette...) donne une boite d'erreur ; on
 * reste alors ou l'on etait (le gestionnaire d'erreurs critiques
 * d'ED repond "Echec" a DOS).
 */

#include <dos.h>
#include <string.h>
#include <ctype.h>
#include "ed.h"

#define FDMAX   256                     /* noms en tout (fichiers + rep.) */
#define PLEN    80                      /* chemins : 79 caracteres au plus */

static char fd_dir[PLEN] = "";          /* repertoire affiche, sans \ final */
static char fd_pat[13] = "*.*";         /* filtre de la liste des fichiers */

static char nm[FDMAX][13];              /* noms ; "[-A-]" pour les lecteurs */
static char *files[FDMAX], *dirs[FDMAX];
static int nfiles, ndirs;

static char field[PLEN];                /* champ "Nom du fichier" */
static char *fd_out;                    /* ou rendre le nom choisi */

/* Elements des boites (indices dans ctl[]) */
#define I_NAME  1                       /* champ du nom */
#define I_PATH  2                       /* repertoire affiche */
#define I_FILES 4                       /* liste des fichiers (Ouvrir) */
#define I_DIRS  6                       /* liste Rep./Lecteur */

static struct dctl ctl[10];
static int is_open;                     /* boite Ouvrir (sinon Enregistrer sous) */

static void upcase(char *s)
{
    for (; *s; s++) {
        if (*s >= 'a' && *s <= 'z') *s -= 32;
        if (*s == '/') *s = '\\';
    }
}

/* Repertoire en cours du lecteur d (0 = A:), sous la forme X:\CHEMIN */
static void drive_dir(int d, char *out)
{
    char t[PLEN];

    out[0] = (char)('A' + d);
    out[1] = ':';
    out[2] = '\\';
    out[3] = 0;
    if (getcurdir(d + 1, t) == 0 && strlen(t) < PLEN - 4)
        strcat(out, t);
    upcase(out);
}

/* Supprime . et .. dans un chemin complet X:\A\B ; sans \ final */
static void normalize(char *p)
{
    char t[PLEN], *s, *e;
    int n = 3, k;

    if (strlen(p) < 3) {                /* "X:" : la racine */
        p[2] = '\\';
        p[3] = 0;
    }
    strncpy(t, p, 3);                   /* "X:\" */
    s = p + 3;
    while (*s) {
        e = s;
        while (*e && *e != '\\') e++;
        k = (int)(e - s);
        if (k == 0 || (k == 1 && s[0] == '.')) {
            ;                           /* rien */
        } else if (k == 2 && s[0] == '.' && s[1] == '.') {
            while (n > 3 && t[n - 1] != '\\') n--;
            if (n > 3) n--;             /* retire aussi le \ */
        } else if (n + k + 1 < PLEN) {
            if (n > 3) t[n++] = '\\';
            memcpy(t + n, s, k);
            n += k;
        }
        s = *e ? e + 1 : e;
    }
    t[n] = 0;
    strcpy(p, t);
}

/* Chemin complet de name, relatif a base (repertoire complet) */
static void resolve(char *base, char *name, char *out)
{
    char s[PLEN];

    strncpy(s, name, PLEN - 1);
    s[PLEN - 1] = 0;
    upcase(s);
    if (s[0] && s[1] == ':') {
        if (s[2] == '\\')
            strcpy(out, s);
        else {
            if (s[0] == base[0]) strcpy(out, base);
            else drive_dir(s[0] - 'A', out);
            if (strlen(out) + strlen(s + 2) + 2 < PLEN) {
                strcat(out, "\\");
                strcat(out, s + 2);
            }
        }
    } else if (s[0] == '\\') {
        out[0] = base[0];
        out[1] = ':';
        strcpy(out + 2, s);
    } else {
        strcpy(out, base);
        if (strlen(out) + strlen(s) + 2 < PLEN) {
            strcat(out, "\\");
            strcat(out, s);
        }
    }
    normalize(out);
}

void fdl_full(char *name, char *out)
{
    resolve(fd_dir, name, out);
}

void fdl_init(void)
{
    if (!getcwd(fd_dir, PLEN) || strlen(fd_dir) < 3)
        drive_dir(getdisk(), fd_dir);
    upcase(fd_dir);
    normalize(fd_dir);
}

/* dir + "\" + name, sans doubler le \ de la racine */
static void join(char *dir, char *name, char *out)
{
    strcpy(out, dir);
    if (out[strlen(out) - 1] != '\\') strcat(out, "\\");
    strcat(out, name);
}

static int is_dir(char *path)
{
    struct ffblk f;

    if (strlen(path) <= 3)              /* racine : X:\ */
        return 1;
    return findfirst(path, &f, FA_DIREC | FA_HIDDEN | FA_SYSTEM) == 0 &&
           (f.ff_attrib & FA_DIREC);
}

static int cmpn(const void *a, const void *b)
{
    return strcmp(*(char **)a, *(char **)b);
}

/* Tri par insertion (peu de noms) */
static void sort(char **v, int n)
{
    int i, j;
    char *t;

    for (i = 1; i < n; i++) {
        t = v[i];
        for (j = i; j > 0 && cmpn(&v[j - 1], &t) > 0; j--)
            v[j] = v[j - 1];
        v[j] = t;
    }
}

/* Lit le repertoire fd_dir ; rend 0 s'il est inaccessible */
static int scan(void)
{
    struct ffblk f;
    char path[PLEN + 13];
    int k = 0, r, d, cur, nd, first;

    nfiles = ndirs = 0;
    join(fd_dir, "*.*", path);          /* repertoires (et test d'acces) */
    r = findfirst(path, &f, FA_DIREC | FA_HIDDEN | FA_SYSTEM);
    if (r != 0 && _doserrno != 2 && _doserrno != 18)
        return 0;
    for (; r == 0 && k < FDMAX - 30; r = findnext(&f))
        if ((f.ff_attrib & FA_DIREC) && strcmp(f.ff_name, ".") != 0) {
            strcpy(nm[k], f.ff_name);
            dirs[ndirs++] = nm[k++];
        }
    first = (ndirs && strcmp(dirs[0], "..") == 0);
    sort(dirs + first, ndirs - first);

    join(fd_dir, fd_pat, path);         /* fichiers selon le filtre */
    for (r = findfirst(path, &f, 0); r == 0 && k < FDMAX - 30; r = findnext(&f)) {
        strcpy(nm[k], f.ff_name);
        files[nfiles++] = nm[k++];
    }
    sort(files, nfiles);

    cur = getdisk();                    /* lecteurs */
    nd = setdisk(cur);
    for (d = 0; d < nd && d < 26 && k < FDMAX; d++) {
        setdisk(d);
        if (getdisk() == d) {
            strcpy(nm[k], "[-A-]");
            nm[k][2] = (char)('A' + d);
            dirs[ndirs++] = nm[k++];
        }
    }
    setdisk(cur);
    return 1;
}

/* Met les listes a jour apres un changement de repertoire */
static void refresh(struct dlg *d)
{
    d->c[I_DIRS].n = ndirs;
    d->c[I_DIRS].val = d->c[I_DIRS].top = 0;
    if (is_open) {
        d->c[I_FILES].n = nfiles;
        d->c[I_FILES].val = d->c[I_FILES].top = 0;
    }
}

/* Boite d'erreur par-dessus la boite en cours */
static void oops(char *what, char *path)
{
    static char *ok[1] = { "OK" };
    static char msg[PLEN + 40];

    strcpy(msg, what);
    strcat(msg, path);
    dlg_box("Erreur", msg, ok, 1, 0, 0);
    if (ui_paint) ui_paint();
}

/* Va dans le repertoire path ; en cas d'echec, boite d'erreur */
static int go(struct dlg *d, char *path)
{
    char old[PLEN];

    strcpy(old, fd_dir);
    strcpy(fd_dir, path);
    normalize(fd_dir);
    if (!scan()) {
        strcpy(fd_dir, old);
        scan();
        oops("Lecteur ou r\202pertoire inaccessible :\n", path);
        refresh(d);
        return 0;
    }
    refresh(d);
    return 1;
}

static int has_wild(char *s)
{
    return strchr(s, '*') || strchr(s, '?');
}

/* Le nom saisi est valide : rend 1 et le chemin complet dans fd_out ;
   sinon (filtre, repertoire...) met la boite a jour et rend 0 */
static int accept(struct dlg *d)
{
    char t[PLEN], full[PLEN], *p, *b;
    int n;

    p = field;                          /* sans espaces autour */
    while (*p == ' ') p++;
    strcpy(t, p);
    n = strlen(t);
    while (n && t[n - 1] == ' ') t[--n] = 0;
    upcase(t);
    if (!n) return 0;

    if (has_wild(t)) {                  /* nouveau filtre, avec ou sans chemin */
        b = t;
        for (p = t; *p; p++)
            if (*p == '\\' || *p == ':') b = p + 1;
        if (strlen(b) > 12) return 0;
        if (b != t) {
            n = (int)(b - t);
            strcpy(full, t);
            full[n] = 0;
            if (n > 1 && full[n - 1] == '\\' && full[n - 2] != ':')
                full[n - 1] = 0;
            resolve(fd_dir, full, full);
            if (!go(d, full)) return 0;
        }
        strcpy(fd_pat, b);
        scan();
        refresh(d);
        dlg_fset(d->c + I_NAME, is_open ? fd_pat : "");
        return 0;
    }
    resolve(fd_dir, t, full);
    if (t[n - 1] == '\\' || t[n - 1] == ':' || is_dir(full)) {
        if (go(d, full))
            dlg_fset(d->c + I_NAME, is_open ? fd_pat : "");
        return 0;
    }
    if (is_open && !fio_exists(full)) { /* on reste dans la boite */
        oops("Fichier introuvable :\n", full);
        return 0;
    }
    strcpy(fd_out, full);
    return 1;
}

static int hook(struct dlg *d, int ev, int i)
{
    char path[PLEN];
    char *s;

    if (ev == DE_MOVE) {
        if (i == I_FILES && nfiles)
            dlg_fset(d->c + I_NAME, files[d->c[I_FILES].val]);
        return 0;
    }
    /* DE_ENTER */
    if (i == I_FILES) {                 /* le fichier choisi, meme si l'on n'a */
        if (!nfiles) return 0;          /* pas bouge (premier ou seul fichier) */
        dlg_fset(d->c + I_NAME, files[d->c[I_FILES].val]);
    }
    if (i == I_DIRS) {
        if (!ndirs) return 0;
        s = dirs[d->c[I_DIRS].val];
        if (s[0] == '[')
            drive_dir(s[2] - 'A', path);
        else
            resolve(fd_dir, s, path);
        if (go(d, path) && is_open)
            dlg_fset(d->c + I_NAME, fd_pat);
        return 0;
    }
    return accept(d);
}

static void set(int i, int type, int row, int col, int w, int h, char *text)
{
    struct dctl *c = ctl + i;

    memset(c, 0, sizeof(*c));
    c->type = type;
    c->row = row;
    c->col = col;
    c->w = w;
    c->h = h;
    c->text = text;
}

static int run(int open, char *init, char *out)
{
    struct dlg d;
    int r, n;

    is_open = open;
    fd_out = out;
    if (!fd_dir[0]) fdl_init();
    if (!scan()) {                      /* repertoire disparu : le courant */
        fdl_init();
        scan();
    }
    strncpy(field, init, PLEN - 1);
    field[PLEN - 1] = 0;

    memset(&d, 0, sizeof(d));
    d.title = open ? "Ouvrir" : "Enregistrer sous";
    d.w = open ? 68 : 52;
    d.h = 21;
    d.sep = 18;
    d.c = ctl;
    d.hook = hook;

    set(0, DC_TEXT, 2, 2, 0, 0, "Nom du fichier :");
    set(I_NAME, DC_EDIT, 2, 19, d.w - 22, 0, 0);
    ctl[I_NAME].buf = field;
    ctl[I_NAME].max = PLEN - 1;
    set(I_PATH, DC_TEXT, 5, 2, d.w - 4, 0, fd_dir);
    if (open) {                         /* Tab : nom, fichiers, rep. */
        set(3, DC_TEXT, 7, 21, 0, 0, "Fichiers");
        set(I_FILES, DC_LIST, 8, 2, 45, 10, 0);
        ctl[I_FILES].cols = 3;
        ctl[I_FILES].item = files;
        set(5, DC_TEXT, 7, 51, 0, 0, "R\202p./Lecteur");
        set(I_DIRS, DC_LIST, 8, 49, 17, 10, 0);
    } else {
        set(3, DC_TEXT, 7, 2, 0, 0, "");
        set(4, DC_TEXT, 7, 2, 0, 0, "");
        set(5, DC_TEXT, 7, 19, 0, 0, "R\202p./Lecteur");
        set(I_DIRS, DC_LIST, 8, 17, 17, 10, 0);
    }
    n = 7;
    ctl[I_DIRS].item = dirs;
    ctl[I_DIRS].cols = 1;
    set(n, DC_BTN, 0, 0, 0, 0, "OK");
    set(n + 1, DC_BTN, 0, 0, 0, 0, "Annuler");
    d.nc = n + 2;
    d.def = n;
    d.cancel = n + 1;
    d.focus = I_NAME;
    refresh(&d);

    r = dlg_run(&d);
    return r == d.def;
}

int fdl_open(char *out)
{
    return run(1, fd_pat, out);
}

/* cur : nom complet du document (ou vide) ; la boite s'ouvre dans son
   repertoire, avec son nom dans le champ */
int fdl_saveas(char *cur, char *out)
{
    char *b, *p;

    b = cur;
    for (p = cur; *p; p++)
        if (*p == '\\' || *p == ':') b = p + 1;
    if (b != cur && b - cur < PLEN) {
        strncpy(fd_dir, cur, b - cur);
        fd_dir[b - cur] = 0;
        normalize(fd_dir);
    }
    return run(0, b, out);
}
