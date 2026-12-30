/*
 * ED.H - Declarations communes de l'editeur ED
 *
 * Cible : MS-DOS reel 16 bits, Microsoft C 6.0, modele medium (depuis la
 * 5.2.0 ; Turbo C 2.0 et modele small avant).
 * Le texte, de taille quelconque, est decoupe en blocs de 16 Ko :
 * pages EMS si possible, sinon blocs DOS en memoire conventionnelle.
 * Une position est un entier 32 bits.
 */

/* Numero de version : defini ici, et nulle part ailleurs */
#define ED_VERSION "5.2.0"

#ifndef EDW_H
#define EDW_H

#include <dos.h>
#include "msc.h"

typedef unsigned short cell_t;      /* caractere + attribut video */
typedef long pos_t;                 /* position dans le texte */

#define NOPOS   (-1L)               /* "aucune position" */

#define SCOLS   80                  /* 80 colonnes */
#define MAXROWS 50                  /* rangees au plus (zoom) */
#define SROWS   scr_h               /* 25, 28, 30, 34 ou 50 rangees */

/* Couleurs facon EDIT */
#define A_TEXT  0x17                /* gris sur bleu */
#define A_SEL   0x71                /* bleu sur gris : selection */
#define A_FRAME 0x17                /* cadre */
#define A_TITLE 0x71                /* nom du fichier, en negatif */
#define A_STAT  0x3F                /* blanc sur cyan : barre d'etat */
#define A_STAT2 0x30                /* noir sur cyan : partie droite */
#define A_WARN  0x4F                /* blanc sur rouge : avertissement */
#define A_SBAR  0x70                /* barre de defilement : noir sur gris */
#define A_THUMB 0x00                /* curseur de la barre : pave noir */

/* Menus (MNU.C) */
#define A_MENU  0x70                /* barre et menus : noir sur gris */
#define A_MHOT  0x7F                /* lettre d'acces : blanc sur gris */
#define A_MSEL  0x07                /* element choisi : gris sur noir */
#define A_MSELH 0x0F                /* ...sa lettre d'acces : blanc sur noir */
#define A_MDIS  0x78                /* element indisponible : gris fonce */
#define A_MSDIS 0x08                /* ...et choisi : gris fonce sur noir */

/* Boites de dialogue (DLG.C) */
#define A_DLG   0x70                /* fond de la boite : noir sur gris */
#define A_DERR  0x4F                /* titre "Erreur" : blanc sur rouge */
#define A_DTIT  0x30                /* autre titre : noir sur cyan */
#define A_DSEL  0x1F                /* bouton choisi : blanc sur bleu */
#define A_DHOT  0x74                /* lettre d'acces rapide : rouge sur gris */
#define A_DHOTS 0x1E                /* ...sur le bouton choisi : jaune sur bleu */
#define A_DSHAD 0x08                /* ombre : gris fonce sur noir */
#define A_DFLD  0x07                /* champ de saisie : gris sur noir */
#define A_DFSEL 0x07                /* texte selectionne du champ */
#define A_DLSEL 0x07                /* element choisi d'une liste active */
#define A_DLSL2 0x70                /* ...liste inactive */
#define A_DBDEF 0x7F                /* crochets du bouton par defaut */

/* Disposition de l'ecran, facon EDIT (ici en 25 rangees) :
 *   rangee 0       barre de menus
 *   rangee 1       haut du cadre, nom du fichier en negatif
 *   rangees 2-22   texte (21 rangees ; SROWS - 4 en general)
 *   rangee 23      bas du cadre
 *   rangee 24      barre d'etat
 */
#define MROW    0                   /* barre de menus */
#define TROW0   2                   /* premiere rangee de texte */
#define TROWS   (SROWS - 4)         /* rangees de texte */
#define TCOL0   1                   /* premiere colonne de texte */
#define TCOLS   78                  /* colonnes 1 a 78 */
#define SROW    (SROWS - 1)         /* barre d'etat */
/* Largeur de coupure des rangees : une colonne de moins que la zone de
 * texte, pour que le curseur puisse se placer apres le dernier caractere
 * d'une rangee pleine. Seul endroit ou cette largeur est definie. */
#define LAYW    (TCOLS - 1)

/* ------------------------------------------------------------ BUF.C */
/*
 * Le texte est une suite de blocs de 16 Ko au plus (voir BUF.C).
 * Les positions vont de 0 a BLEN(). Un pointeur rendu par buf_span()
 * n'est valable que jusqu'au prochain appel d'une fonction buf_*.
 */
extern pos_t b_total;               /* longueur du texte */
extern char *buf_where;             /* "EMS" ou "DOS" */

#define BLEN()    (b_total)

int   buf_init(void);
void  buf_done(void);
void  buf_reset(void);
int   buf_at(pos_t p);
unsigned char far *buf_span(pos_t p, unsigned *n);
int   buf_insch(pos_t p, int c);
int   buf_ins(pos_t p, char *s, unsigned n);
void  buf_del(pos_t p, pos_t n);
int   buf_setclip(pos_t a, pos_t b);
pos_t buf_cliplen(void);
pos_t buf_paste(pos_t p);

/* Reserves : copies de texte hors du document (pages EMS ou DOS) */
#define ST_CLIP   0                 /* presse-papiers */
#define ST_UDEL   1                 /* annulation : texte supprime */
#define ST_UINS   2                 /* annulation : texte insere */
#define ST_JRN    3                 /* journal d'annulation (pile) */
#define ST_RED    4                 /* journal de refaire (pile) */
#define NST       5

void  st_clear(int s);
pos_t st_len(int s);
int   st_set(int s, pos_t a, pos_t b);
int   st_copy(int d, int src, pos_t n);
int   st_putc(int s, int c);
void  st_unputc(int s);
int   st_pushc(int s, int c);
pos_t st_insert(int s, pos_t p);

/* Journaux : piles de modifications (position, texte supprime UDEL,
   texte insere UINS), memorisees dans une reserve */
pos_t jn_len(int j);
int   jn_push(int j, pos_t p);          /* UDEL/UINS -> sommet ; 0 si memoire pleine */
int   jn_pop(int j, pos_t *p);          /* sommet -> UDEL/UINS ; 0 si vide ou memoire pleine */
int   jn_drop_oldest(int j);            /* oublie les plus anciennes ; 0 si vide */
pos_t buf_count(pos_t a, pos_t b, int ch);
pos_t buf_find(pos_t p, int ch);
pos_t buf_rfind(pos_t p, int ch);
pos_t buf_search(pos_t from, char *pat, int n, int exact);   /* exact : casse */
void  buf_mem(unsigned *conv, unsigned *high);
int   buf_check(void);

/* ------------------------------------------------------------ LAY.C */
extern int   lay_w, lay_tab;
extern pos_t lay_cur, lay_sa, lay_sb;
extern int   lay_curcol;

pos_t lay_row(pos_t s, cell_t *out, int ncols);
pos_t row_start(pos_t p);
int   col_of(pos_t r, pos_t p);
pos_t pos_at_col(pos_t r, int goal);

/* ------------------------------------------------------------ SCR.C */
extern cell_t scr_sh[SCOLS * MAXROWS];
extern int scr_h;

int  scr_init(void);
int  scr_vga(void);
void scr_lines(int n);
void scr_done(void);
void scr_flush(void);
void scr_cursor(int row, int col);
void scr_shape(int insert);
void scr_puts(int row, int col, char *s, int attr);
void scr_fill(int row, int col, int n, int ch, int attr);
void scr_attr(int row, int col, int n, int attr);
void scr_shadow(int r0, int c0, int h, int w);
void scr_box(int r0, int c0, int h, int w, int attr);
void scr_hot(int row, int col, char *s, int attr, int hot);

/* ------------------------------------------------------------ KBD.C */
void kbd_init(void);
int  kbd_pending(void);
int  kbd_get(int *shift);
int  key_cmd(int code);
int  kbd_alttap(void);
int  kbd_altdown(void);
int  kbd_wait(void);

/* ------------------------------------------------------------ DLG.C */
extern int dlg_avoid;               /* rangee a ne pas couvrir, ou -1 */
extern void (*ui_paint)(void);      /* redessine tout l'ecran dans scr_sh */

int  dlg_box(char *title, char *text, char *btn[], int nbtn, int def, int esc);
void st_hint(char *s);              /* aide dans la barre d'etat */

/* Elements d'une boite de dialogue complexe (dlg_run) */
#define DC_TEXT  0                  /* texte fixe */
#define DC_EDIT  1                  /* champ de saisie */
#define DC_CHECK 2                  /* case a cocher */
#define DC_LIST  3                  /* liste (cadre compris) */
#define DC_BTN   4                  /* bouton */

struct dctl {
    int  type;
    int  row, col, w, h;            /* dans la boite ; h : listes */
    char *text;                     /* libelle ; DC_TEXT : texte affiche */
    char *buf;                      /* DC_EDIT : texte saisi */
    int  max;                       /* DC_EDIT : longueur maximale */
    int  val;                       /* case : 0/1 ; liste : element choisi */
    int  top;                       /* liste : premier element visible */
    int  n;                         /* liste : nombre d'elements */
    char **item;                    /* liste : elements */
    int  cols;                      /* liste : colonnes (1 = verticale) */
    int  ro;                        /* liste : lecture seule (pas de choix) */
};

struct dlg {
    char *title;
    int  h, w;                      /* taille, cadre et ombre non comprise */
    int  sep;                       /* rangee du trait au-dessus des boutons, ou 0 */
    struct dctl *c;
    int  nc;
    int  focus;                     /* element actif */
    int  def;                       /* bouton par defaut (Entree) */
    int  cancel;                    /* bouton Annuler (Echap) */
    int  (*hook)(struct dlg *d, int ev, int i);
    void *data;                     /* pour le hook */
};

/* Evenements transmis au hook ; il rend 1 pour fermer la boite */
#define DE_ENTER  1                 /* Entree, ou bouton i actionne */
#define DE_MOVE   2                 /* l'element choisi de la liste i a change */

int  dlg_run(struct dlg *d);        /* rend l'indice du bouton, ou d->cancel */
void dlg_fset(struct dctl *c, char *s); /* change le texte d'un champ */

/* ------------------------------------------------------------ MNU.C */
extern int (*mnu_enabled)(int cmd);
int  mnu_run(int first);            /* rend une commande C_*, ou C_NONE */
void mnu_bar(int sel, int hot);     /* dessine la barre de menus */
int  mnu_alt(int code);             /* Alt+lettre : indice du menu, ou -1 */

/* ------------------------------------------------------------ FDL.C */
int  fdl_open(char *out);           /* 1 : nom complet du fichier dans out */
int  fdl_saveas(char *cur, char *out);
void fdl_init(void);
void fdl_full(char *name, char *out);   /* chemin complet en majuscules */

/* ------------------------------------------------------------ FIO.C */
#define FIO_OK      0
#define FIO_NOFILE  1
#define FIO_NOMEM   2
#define FIO_ERR     3
#define FIO_VERIFY  4

int fio_load(char *name);
int fio_save(char *name);
int  fio_autosave(char *name);
void fio_savname(char *name, char *sav);
void fio_unsav(char *name);
int  fio_hassav(char *name);
int  fio_exists(char *name);
void cfg_init(char *exe);
int  cfg_get(char *name, char *val, int max);
int  cfg_set(char *name, char *val);

/* ------------------------------------------------------------ KBD.C */
unsigned long kbd_ticks(void);
void kbd_idle(void);

/* ------------------------------------------------- Codes de touches */
/* Caractere ASCII tel quel (1..255), touche etendue = 0x100 | scancode */
#define KX(s)     (0x100 | (s))
#define CTRL(c)   ((c) & 0x1F)

#define K_UP      KX(0x48)
#define K_DOWN    KX(0x50)
#define K_LEFT    KX(0x4B)
#define K_RIGHT   KX(0x4D)
#define K_HOME    KX(0x47)
#define K_END     KX(0x4F)
#define K_PGUP    KX(0x49)
#define K_PGDN    KX(0x51)
#define K_INS     KX(0x52)
#define K_DEL     KX(0x53)
#define K_CLEFT   KX(0x73)
#define K_CRIGHT  KX(0x74)
#define K_CHOME   KX(0x77)
#define K_CEND    KX(0x75)
#define K_CPGUP   KX(0x84)
#define K_CPGDN   KX(0x76)
#define K_CUP     KX(0x8D)
#define K_CDOWN   KX(0x91)
#define K_CDEL    KX(0x93)

#define K_F1      KX(0x3B)
#define K_F3      KX(0x3D)
#define K_F10     KX(0x44)
#define K_CMINUS  31                /* Ctrl+- (avec Maj : Ctrl+_) */
#define K_CPMINUS KX(0x8E)          /* Ctrl+-, pave numerique */
#define K_CPPLUS  KX(0x90)          /* Ctrl++, pave numerique */
#define K_STAB    KX(0x0F)          /* Maj+Tab */
#define K_CTRLH   0x208             /* Ctrl+H (distinct de Retour arriere) */
#define K_ALTTAP  0x300             /* Alt appuye puis relache seul */

#define K_BKSP    8
#define K_TAB     9
#define K_ENTER   13
#define K_ESC     27
#define K_CBKSP   127

/* ------------------------------------------------------- Commandes */
enum {
    C_NONE = 0,
    C_LEFT, C_RIGHT, C_UP, C_DOWN, C_HOME, C_END, C_PGUP, C_PGDN,
    C_TOP, C_BOTTOM, C_WLEFT, C_WRIGHT, C_PARUP, C_PARDOWN,
    C_BKSP, C_DEL, C_WBKSP, C_WDEL, C_ENTER, C_TAB, C_INS, C_ESC,
    C_SELALL, C_COPY, C_CUT, C_PASTE, C_FIND, C_FINDNEXT,
    C_SAVE, C_OPEN, C_NEW, C_QUIT, C_UNDO, C_REDO, C_ABOUT,
    C_SAVEAS, C_REPLACE, C_KEYS, C_CLEAR, C_MENU, C_ZOOMOUT, C_ZOOMIN
};

#endif
