/*
 * MNU.C - Barre de menus et menus deroulants, facon EDIT
 *
 * La barre occupe la rangee 0. Alt seul (appuye puis relache) ou F10
 * l'active : les lettres d'acces s'allument, Gauche/Droite changent de
 * menu, Entree, Bas ou la lettre d'acces le deroulent. Dans un menu :
 * Haut/Bas choisissent, Entree ou la lettre d'acces executent,
 * Gauche/Droite passent au menu voisin, Echap ou Alt referment tout.
 * Alt+lettre ouvre directement un menu.
 *
 * mnu_run() rend la commande choisie (C_*, voir ED.H) ; l'editeur
 * l'execute comme si on avait tape son raccourci. Les menus ne savent
 * rien de l'editeur : ils redessinent le fond par ui_paint() et
 * demandent a mnu_enabled() si une commande est disponible (sinon,
 * elle est grisee et ne peut pas etre choisie).
 *
 * Pour changer un menu, il suffit de modifier les tables ci-dessous :
 * '&' precede la lettre d'acces, un libelle nul est un trait.
 */

#include <string.h>
#include <ctype.h>
#include "ed.h"

struct mitem {
    char *label;
    char *key;                  /* raccourci affiche a droite */
    int  cmd;
    char *help;                 /* aide dans la barre d'etat */
};

struct menu {
    char *title;
    int  col;                   /* colonne du titre dans la barre */
    struct mitem *it;
    int  n;
};

static struct mitem m_file[] = {
    { "&Nouveau",              "Ctrl+N",     C_NEW,
      "Commence un nouveau document" },
    { "&Ouvrir...",            "Ctrl+O",     C_OPEN,
      "Charge un fichier existant" },
    { "&Enregistrer",          "Ctrl+S",     C_SAVE,
      "Enregistre le document sous son nom" },
    { "En&registrer sous...",  "Maj+Ctrl+S", C_SAVEAS,
      "Enregistre le document sous un autre nom" },
    { 0, 0, 0, 0 },
    { "&Quitter",              "Ctrl+Q",     C_QUIT,
      "Quitte ED" }
};

static struct mitem m_edit[] = {
    { "&Annuler",              "Ctrl+Z",     C_UNDO,
      "Annule la derni\212re modification" },
    { "&Refaire",              "Ctrl+Y",     C_REDO,
      "Refait ce qui a \202t\202 annul\202" },
    { 0, 0, 0, 0 },
    { "Co&uper",               "Ctrl+X",     C_CUT,
      "Supprime le texte s\202lectionn\202 et le copie dans le presse-papiers" },
    { "&Copier",               "Ctrl+C",     C_COPY,
      "Copie le texte s\202lectionn\202 dans le presse-papiers" },
    { "C&oller",               "Ctrl+V",     C_PASTE,
      "Ins\212re le contenu du presse-papiers" },
    { "&Effacer",              "Suppr",      C_CLEAR,
      "Supprime le texte s\202lectionn\202 sans le copier" },
    { 0, 0, 0, 0 },
    { "&Tout s\202lectionner",   "Ctrl+A",     C_SELALL,
      "S\202lectionne tout le texte" }
};

static struct mitem m_view[] = {
    { "Zoom a&rri\212re",        "Ctrl+-",     C_ZOOMOUT,
      "Caract\212res plus petits, plus de lignes \205 l'\202cran" },
    { "Zoom a&vant",           "Maj+Ctrl+-", C_ZOOMIN,
      "Caract\212res plus grands, moins de lignes \205 l'\202cran" }
};

static struct mitem m_search[] = {
    { "&Chercher...",          "Ctrl+F",     C_FIND,
      "Cherche le texte sp\202cifi\202" },
    { "&Poursuivre la recherche", "Ctrl+G",  C_FINDNEXT,
      "Cherche l'occurrence suivante du m\210me texte" },
    { "&Remplacer...",         "Ctrl+H",     C_REPLACE,
      "Remplace un texte par un autre" }
};

static struct mitem m_help[] = {
    { "&Clavier",              "F1",         C_KEYS,
      "Affiche la liste des raccourcis clavier" },
    { 0, 0, 0, 0 },
    { "&A propos de...",       "Ctrl+P",     C_ABOUT,
      "Version d'ED et m\202moire utilis\202e" }
};

#define NITEMS(a) (sizeof(a) / sizeof(a[0]))

static struct menu menus[] = {
    { "&Fichier",   1,  m_file,   NITEMS(m_file)   },
    { "&Edition",   10, m_edit,   NITEMS(m_edit)   },
    { "Affic&hage", 19, m_view,   NITEMS(m_view)   },
    { "&Recherche", 30, m_search, NITEMS(m_search) },
    { "&Aide",      73, m_help,   NITEMS(m_help)   }
};
#define NMENU NITEMS(menus)

static int all_enabled(int cmd)
{
    return cmd != 0;
}

int (*mnu_enabled)(int cmd) = all_enabled;

/* Lettre d'acces d'un libelle (majuscule), 0 s'il n'y en a pas */
static int hotkey(char *s)
{
    for (; *s; s++)
        if (*s == '&' && s[1])
            return toupper((unsigned char)s[1]);
    return 0;
}

/* Longueur affichee (sans le '&') */
static int dlen(char *s)
{
    int n = 0;

    for (; *s; s++)
        if (*s != '&') n++;
    return n;
}

/* Barre de menus ; sel : menu en surbrillance (-1 : aucun) ;
   hot : lettres d'acces allumees (barre active) */
void mnu_bar(int sel, int hot)
{
    int i, a;

    scr_fill(MROW, 0, SCOLS, ' ', A_MENU);
    for (i = 0; i < (int)NMENU; i++) {
        a = (i == sel) ? A_MSEL : A_MENU;
        scr_fill(MROW, menus[i].col, dlen(menus[i].title) + 2, ' ', a);
        scr_hot(MROW, menus[i].col + 1, menus[i].title, a,
                hot ? (i == sel ? A_MSELH : A_MHOT) : 0);
    }
}

/* Alt+lettre (touche etendue) : indice du menu, ou -1. Les codes sont
   ceux des touches physiques : en AZERTY, Alt+A arrive comme Alt+Q. */
int mnu_alt(int code)
{
    switch (code) {
    case KX(0x21): return 0;                /* F */
    case KX(0x12): return 1;                /* E */
    case KX(0x23): return 2;                /* H (Affichage) */
    case KX(0x13): return 3;                /* R */
    case KX(0x1E):                          /* A (QWERTY) */
    case KX(0x10): return 4;                /* A (AZERTY) */
    }
    return -1;
}

/* Geometrie du menu deroulant m */
static void geom(int m, int *x, int *w, int *lw)
{
    struct menu *M = menus + m;
    int i, ml = 0, mk = 0, k;

    for (i = 0; i < M->n; i++)
        if (M->it[i].label) {
            k = dlen(M->it[i].label);
            if (k > ml) ml = k;
            k = strlen(M->it[i].key);
            if (k > mk) mk = k;
        }
    *lw = ml;
    *w = ml + mk + 7;                       /* cadre, marges, ecart */
    *x = M->col;
    if (*x + *w + 2 > SCOLS) *x = SCOLS - *w - 2;
}

static void draw_drop(int m, int sel)
{
    struct menu *M = menus + m;
    struct mitem *it;
    int x, w, lw, i, r, a, ok;

    geom(m, &x, &w, &lw);
    scr_box(MROW + 1, x, M->n + 2, w, A_MENU);
    for (i = 0; i < M->n; i++) {
        it = M->it + i;
        r = MROW + 2 + i;
        if (!it->label) {                   /* trait */
            scr_fill(r, x, w, 0xC4, A_MENU);
            scr_fill(r, x, 1, 0xC3, A_MENU);
            scr_fill(r, x + w - 1, 1, 0xB4, A_MENU);
            continue;
        }
        ok = mnu_enabled(it->cmd);
        if (i == sel) a = ok ? A_MSEL : A_MSDIS;
        else a = ok ? A_MENU : A_MDIS;
        scr_fill(r, x + 1, w - 2, ' ', a);
        scr_hot(r, x + 2, it->label, a, ok ? (i == sel ? A_MSELH : A_MHOT) : 0);
        scr_puts(r, x + w - 2 - strlen(it->key), it->key, a);
    }
    scr_shadow(MROW + 1, x, M->n + 2, w);
}

/* Element suivant (dir = 1) ou precedent (-1), en sautant les traits */
static int step(int m, int i, int dir)
{
    int n = menus[m].n, k;

    for (k = 0; k < n; k++) {
        i = (i + dir + n) % n;
        if (menus[m].it[i].label) return i;
    }
    return 0;
}

int mnu_run(int first)
{
    int m = first < 0 ? 0 : first, drop = first >= 0, sel = 0;
    int k, sh, i, h;
    struct mitem *it;

    for (;;) {
        if (ui_paint) ui_paint();
        mnu_bar(m, 1);
        if (drop) {
            draw_drop(m, sel);
            it = menus[m].it + sel;
            st_hint(it->help);
        } else
            st_hint("ENTREE=Menu  ECHAP=Annuler  FLECHE=El\202ment suivant");
        scr_cursor(SROWS, 0);                   /* curseur cache */
        scr_flush();

        if (kbd_wait()) return C_NONE;          /* Alt seul : on referme */
        k = kbd_get(&sh);

        if (k == K_ESC || k == K_F10) return C_NONE;
        if ((h = mnu_alt(k)) >= 0) {
            m = h;
            drop = 1;
            sel = 0;
            continue;
        }
        if (k == K_LEFT || k == K_RIGHT) {
            m = (m + (k == K_RIGHT ? 1 : NMENU - 1)) % NMENU;
            sel = 0;
            continue;
        }
        if (!drop) {
            if (k == K_ENTER || k == K_DOWN || k == K_UP) {
                drop = 1;
                sel = 0;
            } else if (k > 32 && k < 256) {
                for (i = 0; i < (int)NMENU; i++)
                    if (hotkey(menus[i].title) == toupper(k)) {
                        m = i;
                        drop = 1;
                        sel = 0;
                    }
            }
            continue;
        }
        if (k == K_DOWN) sel = step(m, sel, 1);
        else if (k == K_UP) sel = step(m, sel, -1);
        else if (k == K_HOME) sel = step(m, menus[m].n - 1, 1);
        else if (k == K_END) sel = step(m, 0, -1);
        else if (k == K_ENTER) {
            it = menus[m].it + sel;
            if (mnu_enabled(it->cmd)) return it->cmd;
        } else if (k > 32 && k < 256) {
            for (i = 0; i < menus[m].n; i++) {
                it = menus[m].it + i;
                if (it->label && hotkey(it->label) == toupper(k)) {
                    if (mnu_enabled(it->cmd)) return it->cmd;
                    sel = i;
                }
            }
        }
    }
}
