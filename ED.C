/*
 * ED.C - ED : editeur de texte pour MS-DOS avec retour automatique
 *         a la ligne, pour des fichiers de plusieurs Mo
 *
 * Limites : environ 500ko en m‚moire conventionnelle,
 *           8Mo en m‚moire pagin‚e (HIMEM.SYS /NUMHANDLES=128)
 *           Prevoir environ trois fois la taille du texte en m‚moire
 *
 * Compilation (Turbo C 2.0, modele small) : voir MAKE.BAT
 * Usage : ED [fichier]
 *
 * Boucle principale : on lit une touche, on l'execute, et on ne
 * redessine que s'il ne reste plus de touche en attente. Les
 * repetitions rapides ne s'accumulent donc jamais en retard.
 */

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ed.h"

unsigned _heaplen = 1024;       /* tas proche : presque inutilise */
unsigned _stklen = 4096;      /* boites de dialogue imbriquees */

static pos_t cur = 0;           /* position du curseur */
static pos_t anchor = NOPOS;    /* autre bout de la selection */
static pos_t top = 0;           /* debut de la rangee en haut d'ecran */
static pos_t curpara = 1, npara = 1, clipnl = 0;
static int goal = -1;           /* colonne visee par Haut/Bas */
static int insmode = 1, dirty = 0, neednorm = 0, quit = 0;
static int asdirty = 0;          /* modifie depuis la derniere sauvegarde auto */
static unsigned long lastsave = 0, lastkey = 0;   /* tops d'horloge */

#define T_AUTO   1092L          /* 60 s : sauvegarde automatique... */
#define T_PAUSE  36L            /* ...apres 2 s sans frappe... */
#define T_FORCE  2184L          /* ...ou au bout de 120 s quoi qu'il arrive */
#define T_MSG    55L            /* 3 s : duree d'un message d'information */
static int trows;               /* rangees de texte */
static int crow = 0, ccol = 0;  /* curseur a l'ecran */
static char fname[81];
static char *msg = 0;           /* message de la ligne du bas, ou 0 */
static int msg_warn = 0;        /* avertissement (rouge) et non information */
static unsigned long msg_t = 0; /* top d'horloge de son affichage */
static int as_failed = 0;       /* sauvegarde auto en echec, boite deja montree */
static char findstr[64];       /* texte cherche */
static char repstr[64];         /* texte de remplacement */
static int f_case = 0, f_word = 0;  /* differencier la casse, mot entier */
static int bar_hot = 0;         /* Alt enfonce : lettres d'acces des menus allumees */
static pos_t rs[4 * MAXROWS + 1];

/*
 * Message dans la ligne du bas (la bordure du cadre, remplacee un
 * instant). Information : noir sur cyan, 3 s ou jusqu'a la touche
 * suivante. Avertissement : blanc sur rouge, jusqu'a la touche suivante.
 * Les erreurs a acquitter passent par err_box().
 */
static void say(char *s, int warn)
{
    msg = s;
    msg_warn = warn;
    msg_t = kbd_ticks();
}

static int on_break(void)
{
    return 1;                   /* ignorer Ctrl+Break */
}

/*
 * Erreur critique (disquette absente, disque protege...) : on repond
 * "Echec" a DOS, qui rend une erreur a open()/write(). Sans cela, DOS
 * proposerait "Abandonner", qui tuerait ED sans liberer l'EMS.
 */
static int on_crit(void)    /* les 4 parametres passes par harderr() sont ignores */
{
    hardresume(3);
    return 3;
}

/* ---------------------------------------------------------------- etat */

static int has_sel(void)  { return anchor != NOPOS && anchor != cur; }
static pos_t sel_a(void)  { return anchor < cur ? anchor : cur; }
static pos_t sel_b(void)  { return anchor < cur ? cur : anchor; }

static void set_cur(pos_t p)
{
    pos_t L = BLEN();

    if (p > L) p = L;
    if (p == 0) curpara = 1;
    else if (p == L) curpara = npara;
    else if (p > cur) curpara += buf_count(cur, p, '\n');
    else if (p < cur) curpara -= buf_count(p, cur, '\n');
    cur = p;
}

static void move_to(pos_t p, int shift)
{
    if (shift) {
        if (anchor == NOPOS) anchor = cur;
    } else
        anchor = NOPOS;
    set_cur(p);
}

static void u_reset(void);
static int hist_yield(void);

static void new_doc(void)
{
    cur = top = 0;
    anchor = NOPOS;
    curpara = 1;
    npara = buf_count(0, BLEN(), '\n') + 1;
    dirty = asdirty = 0;
    as_failed = 0;
    lastsave = kbd_ticks();
    goal = -1;
    neednorm = 0;
    u_reset();
}

/* ---------------------------------------------------------- edition */

static void del_range(pos_t a, pos_t b)
{
    pos_t k;

    anchor = NOPOS;               /* une ancre perimee pointerait n'importe ou */
    if (b <= a) return;
    set_cur(a);
    k = buf_count(a, b, '\n');
    buf_del(a, b - a);
    npara -= k;
    if (a < top) top = (top >= b) ? top - (b - a) : a;
    dirty = asdirty = 1;
    neednorm = 1;
}

static void del_sel(void)
{
    if (has_sel()) del_range(sel_a(), sel_b());
    anchor = NOPOS;
}

/* Insere une reserve au curseur ; rend le nombre d'octets inseres.
   nlknown : sauts de ligne de la reserve s'ils sont connus, sinon -1 */
static pos_t ins_store(int s, pos_t nlknown)
{
    pos_t n = st_len(s), done, nl;

    if (n == 0) return 0;
    done = st_insert(s, cur);
    while (done == 0 && hist_yield())
        done = st_insert(s, cur);
    if (done == 0) {
        say("Memoire pleine", 1);
        return 0;
    }
    nl = (done == n && nlknown >= 0) ? nlknown : buf_count(cur, cur + done, '\n');
    if (done < n) say("Memoire pleine : insertion incomplete", 1);
    if (cur < top) top += done;
    cur += done;
    curpara += nl;
    npara += nl;
    dirty = asdirty = 1;
    neednorm = 1;
    return done;
}

/* ------------------------------------------------------ annulation */

/*
 * Annulation a plusieurs niveaux, limitee seulement par la memoire.
 *
 * La modification courante (position u_p, texte supprime ST_UDEL, texte
 * insere ST_UINS) reste "ouverte" tant que la frappe peut l'allonger.
 * Les precedentes sont rangees dans le journal ST_JRN (pile) ; celles
 * qu'on a annulees sont dans ST_RED. Chronologiquement :
 *
 *      ST_JRN (de la plus ancienne a la plus recente), courante,
 *      puis ST_RED (de la plus recente a la plus ancienne)
 *
 * Annuler remplace, en u_p, le texte insere par le texte supprime ;
 * Refaire fait l'inverse. Une nouvelle modification vide ST_RED.
 *
 * Les frappes successives forment une seule modification, comme dans
 * Word : une suite de caracteres tapes (Retour arriere compris, pour
 * corriger une faute), une suite de Retour arriere, une suite de Suppr.
 * Tout autre commande (deplacement, collage...) termine le groupe.
 *
 * Quand la memoire manque (pour le texte comme pour l'historique), on
 * oublie d'abord ST_RED, puis les plus anciennes modifications : jamais
 * la courante. Si une modification ne peut pas etre memorisee, tout
 * l'historique est abandonne : il ne correspondrait plus au texte.
 */
#define R_NONE  0
#define R_TYPE  1                       /* frappe */
#define R_BKSP  2                       /* Retour arriere */
#define R_DEL   3                       /* Suppr */

static int u_have = 0;          /* une modification courante existe */
static int u_undone = 0;        /* ...et elle est annulee : Refaire possible */
static int u_lost = 0;          /* la derniere n'a pas pu etre memorisee */
static int u_run = R_NONE;      /* groupe qui peut encore s'allonger */
static int u_keep = 0;          /* la commande en cours l'a allonge */
static pos_t u_p = 0;

/* Oublie la modification courante seulement */
static void u_forget(void)
{
    st_clear(ST_UDEL);
    st_clear(ST_UINS);
    u_have = u_undone = 0;
    u_run = R_NONE;
}

/* Oublie tout l'historique */
static void u_reset(void)
{
    u_forget();
    st_clear(ST_JRN);
    st_clear(ST_RED);
    u_lost = 0;
}

/* Une modification n'a pas pu etre memorisee */
static void u_fail(void)
{
    u_reset();
    u_lost = 1;
}

/* Libere de la memoire : "refaire" d'abord, puis les plus anciennes
   modifications (jamais la courante). Rend 1 si quelque chose a ete libere. */
static int hist_yield(void)
{
    if (jn_len(ST_RED)) {
        st_clear(ST_RED);
        return 1;
    }
    if (jn_len(ST_JRN)) {
        jn_drop_oldest(ST_JRN);
        return 1;
    }
    return 0;
}

/* Ajoute un octet a une reserve de la modification courante */
static int u_putc(int s, int c)
{
    while (!st_putc(s, c))
        if (!hist_yield()) return 0;
    return 1;
}

/* Le groupe en cours peut-il s'allonger en genre "run" ? */
static int u_cont(int run)
{
    return u_have && !u_undone && u_run == run;
}

/* La modification courante rejoint le journal. Rend 0 si elle n'a pas
   pu y etre rangee : l'historique est alors abandonne. */
static int u_commit(void)
{
    if (!u_have) return 1;
    if (u_undone || (st_len(ST_UDEL) == 0 && st_len(ST_UINS) == 0)) {
        u_forget();                     /* annulee (rien a refaire) ou vide */
        return 1;
    }
    while (!jn_push(ST_JRN, u_p))
        if (!jn_drop_oldest(ST_JRN)) {
            u_reset();
            return 0;
        }
    u_forget();
    return 1;
}

/* Nouvelle modification en a : [a, b) va etre supprime */
static void u_begin(pos_t a, pos_t b, int run)
{
    st_clear(ST_RED);                   /* plus de "refaire" */
    u_commit();
    u_lost = 0;
    u_p = a;
    while (!st_set(ST_UDEL, a, b))
        if (!hist_yield()) {
            u_fail();
            return;
        }
    u_have = 1;
    u_run = run;
    u_keep = 1;
}

/* Suppression de [a, b) d'un seul coup (selection, mot, couper) */
static void del_rec(pos_t a, pos_t b)
{
    if (b > a) u_begin(a, b, R_NONE);
    del_range(a, b);
}

static void del_sel_rec(void)
{
    if (has_sel()) del_rec(sel_a(), sel_b());
    anchor = NOPOS;
}

/* Retour arriere d'un caractere (sans selection) */
static void bksp_char(void)
{
    int c = buf_at(cur - 1);
    pos_t li = st_len(ST_UINS);

    if (u_cont(R_TYPE) && li > 0 && cur == u_p + li) {
        st_unputc(ST_UINS);             /* faute corrigee pendant la frappe */
        u_keep = 1;
    } else if ((u_cont(R_TYPE) || u_cont(R_BKSP)) && li == 0 &&
               cur == u_p && st_pushc(ST_UDEL, c)) {
        u_p--;                          /* le groupe recule */
        u_keep = 1;
    } else
        u_begin(cur - 1, cur, R_BKSP);
    del_range(cur - 1, cur);
}

/* Suppr d'un caractere (sans selection) */
static void del_char(void)
{
    if (u_cont(R_DEL) && st_len(ST_UINS) == 0 && cur == u_p) {
        if (u_putc(ST_UDEL, buf_at(cur)))
            u_keep = 1;
        else
            u_fail();
    } else
        u_begin(cur, cur + 1, R_DEL);
    del_range(cur, cur + 1);
}

/* La courante ne convient pas : va chercher dans les journaux la
   modification a annuler (redo = 0) ou a refaire (redo = 1).
   Rend 0 s'il n'y en a pas. */
static int u_fetch(int redo)
{
    pos_t p;

    if (!redo) {
        if (jn_len(ST_JRN) == 0) return 0;
        if (u_have) {                   /* la courante, annulee, passe dans "refaire" */
            while (!jn_push(ST_RED, u_p))
                if (!jn_drop_oldest(ST_JRN)) return 0;
            u_forget();
        }
        while (!jn_pop(ST_JRN, &p))
            if (jn_len(ST_JRN) == 0 || !hist_yield()) return 0;
        u_have = 1;
        u_undone = 0;
    } else {
        if (jn_len(ST_RED) == 0) return 0;
        if (u_have && !u_commit()) return 0;
        while (!jn_pop(ST_RED, &p))
            if (jn_len(ST_RED) == 0 || !hist_yield()) return 0;
        u_have = 1;
        u_undone = 1;
    }
    u_p = p;
    u_run = R_NONE;
    return 1;
}

/* Annuler (redo = 0) ou refaire (redo = 1) */
static void do_undo(int redo)
{
    pos_t rem, want, done;

    if (!u_have || u_undone != redo) {
        if (!u_fetch(redo)) {
            if (u_lost)
                say("Annulation impossible : memoire insuffisante", 1);
            else
                say(redo ? "Rien a refaire" : "Rien a annuler", 0);
            return;
        }
    }
    rem = st_len(redo ? ST_UDEL : ST_UINS);
    want = st_len(redo ? ST_UINS : ST_UDEL);
    if (u_p + rem > BLEN()) {           /* ne devrait jamais arriver */
        u_reset();
        say("Annulation impossible", 1);
        return;
    }
    anchor = NOPOS;
    set_cur(u_p);
    del_range(u_p, u_p + rem);
    done = ins_store(redo ? ST_UINS : ST_UDEL, -1);
    if (done < want) {                  /* memoire pleine : a moitie fait */
        u_reset();
        return;
    }
    if (!redo && want) anchor = u_p;    /* texte retabli selectionne */
    u_undone = !redo;
    u_run = R_NONE;
    say(redo ? "Modification refaite" : "Modification annulee", 0);
}

static void type_char(int c)
{
    if (has_sel()) {
        u_begin(sel_a(), sel_b(), R_TYPE);
        del_sel();
    } else if (u_cont(R_TYPE) && cur == u_p + st_len(ST_UINS))
        u_keep = 1;                     /* la frappe continue */
    else
        u_begin(cur, cur, R_TYPE);
    if (!insmode && c != '\n' && cur < BLEN() && buf_at(cur) != '\n') {
        if (u_have && !u_putc(ST_UDEL, buf_at(cur))) u_fail();
        del_range(cur, cur + 1);
    }
    while (!buf_insch(cur, c))
        if (!hist_yield()) {
            say("Memoire pleine", 1);
            return;
        }
    if (u_have && !u_putc(ST_UINS, c)) u_fail();
    if (cur < top) top++;
    cur++;
    if (c == '\n') { npara++; curpara++; }
    dirty = asdirty = 1;
    neednorm = 1;
}

/* --------------------------------------------------------- mouvements */

static void line_up(int shift)
{
    pos_t r = row_start(cur);

    if (goal < 0) goal = col_of(r, cur);
    if (r == 0) {
        if (shift) move_to(0, shift);
        return;
    }
    move_to(pos_at_col(row_start(r - 1), goal), shift);
}

static void line_down(int shift)
{
    pos_t r = row_start(cur), e;

    if (goal < 0) goal = col_of(r, cur);
    e = lay_row(r, (cell_t *)0, 0);
    if (e > BLEN()) {
        if (shift) move_to(BLEN(), shift);
        return;
    }
    move_to(pos_at_col(e, goal), shift);
}

static void page_down(int shift)
{
    pos_t r = row_start(cur), e, L = BLEN();
    int i;

    if (goal < 0) goal = col_of(r, cur);
    for (i = 0; i < trows - 1; i++) {
        e = lay_row(r, (cell_t *)0, 0);
        if (e > L) break;
        r = e;
        e = lay_row(top, (cell_t *)0, 0);
        if (e <= L) top = e;
    }
    move_to(pos_at_col(r, goal), shift);
}

static void page_up(int shift)
{
    pos_t r = row_start(cur);
    int i;

    if (goal < 0) goal = col_of(r, cur);
    for (i = 0; i < trows - 1 && r > 0; i++) {
        r = row_start(r - 1);
        if (top > 0) top = row_start(top - 1);
    }
    move_to(pos_at_col(r, goal), shift);
}

static pos_t row_end(pos_t p)
{
    pos_t e = lay_row(row_start(p), (cell_t *)0, 0);
    return e > BLEN() ? BLEN() : e - 1;
}

static int isword(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c >= 128;
}

/* Debut du mot precedent / du mot suivant (convention DOS et Word) */
static pos_t word_left(pos_t p)
{
    while (p > 0 && !isword(buf_at(p - 1))) p--;
    while (p > 0 && isword(buf_at(p - 1))) p--;
    return p;
}

static pos_t word_right(pos_t p)
{
    pos_t L = BLEN();

    while (p < L && isword(buf_at(p))) p++;
    while (p < L && !isword(buf_at(p))) p++;
    return p;
}

static pos_t para_up(pos_t p)
{
    pos_t q;

    if (p > 0 && buf_at(p - 1) == '\n') p--;
    q = buf_rfind(p, '\n');
    return q == NOPOS ? 0 : q + 1;
}

static pos_t para_down(pos_t p)
{
    pos_t q = buf_find(p, '\n');
    return q == NOPOS ? BLEN() : q + 1;
}

/* ------------------------------------------------------------ ecran */

/*
 * Barre d'etat (derniere rangee) : a gauche, le message en cours ou
 * l'aide permanente ; a droite, le mode de frappe (INS ou RFP).
 * Information : blanc sur cyan, 3 s ou jusqu'a la touche suivante.
 * Avertissement : blanc sur rouge, jusqu'a la touche suivante.
 */
#define SDIV    (SCOLS - 6)             /* colonne du separateur */

static void draw_status(void)
{
    int a = (msg && msg_warn) ? A_WARN : A_STAT;

    scr_fill(SROW, 0, SDIV, ' ', a);
    scr_puts(SROW, 1, msg ? msg : "ED " ED_VERSION "   F1=Aide   ALT=Activer le menu", a);
    scr_fill(SROW, SDIV, SCOLS - SDIV, ' ', A_STAT2);
    scr_fill(SROW, SDIV, 1, 0xB3, A_STAT2);
    scr_puts(SROW, SDIV + 2, insmode ? "INS" : "RFP", A_STAT2);
}

/* Cadre du texte : rangees TROW0 - 1 et TROW0 + TROWS */
static void draw_frame(void)
{
    int r, rb = TROW0 + TROWS;

    scr_fill(TROW0 - 1, 0, SCOLS, 0xC4, A_FRAME);
    scr_fill(TROW0 - 1, 0, 1, 0xDA, A_FRAME);
    scr_fill(TROW0 - 1, SCOLS - 1, 1, 0xBF, A_FRAME);
    for (r = TROW0; r < rb; r++) {
        scr_fill(r, 0, 1, 0xB3, A_FRAME);
        scr_fill(r, SCOLS - 1, 1, 0xB3, A_FRAME);
    }
    scr_fill(rb, 0, SCOLS, 0xC4, A_FRAME);
    scr_fill(rb, 0, 1, 0xC0, A_FRAME);
    scr_fill(rb, SCOLS - 1, 1, 0xD9, A_FRAME);
}

/*
 * Barre de defilement verticale, comme EDIT, dans la colonne droite
 * du cadre : fleches en haut et en bas, rail grise, curseur noir place
 * selon la position du curseur dans le texte. Non cliquable.
 */
static void draw_scroll(void)
{
    pos_t L = BLEN();
    int nrail = TROWS - 2, k;

    scr_fill(TROW0, SCOLS - 1, 1, 0x18, A_SBAR);                /* fleche haut */
    scr_fill(TROW0 + TROWS - 1, SCOLS - 1, 1, 0x19, A_SBAR);    /* fleche bas */
    for (k = 0; k < nrail; k++)
        scr_fill(TROW0 + 1 + k, SCOLS - 1, 1, 0xB0, A_SBAR);    /* rail */
    k = L ? (int)((unsigned long)cur * (nrail - 1) / L) : 0;
    scr_fill(TROW0 + 1 + k, SCOLS - 1, 1, ' ', A_THUMB);        /* curseur */
}

/* Nom du fichier centre dans le haut du cadre, en negatif */
static void draw_title(void)
{
    char t[40], *p, *base;
    int n = 0;

    base = fname;
    for (p = fname; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':') base = p + 1;
    if (!*base) base = "SANS-NOM";
    t[n++] = ' ';
    for (p = base; *p && n < 30; p++)
        t[n++] = (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
    if (dirty) { t[n++] = ' '; t[n++] = '*'; }
    t[n++] = ' ';
    t[n] = 0;
    scr_fill(TROW0 - 1, 1, SCOLS - 2, 0xC4, A_FRAME);
    scr_puts(TROW0 - 1, (SCOLS - n) / 2, t, A_TITLE);
}

static void ensure_visible(void)
{
    pos_t rc, r, L = BLEN();
    int i, lim = 4 * trows;

    if (top > L) top = L;
    if (neednorm) {
        top = row_start(top);
        neednorm = 0;
    }
    rc = row_start(cur);
    if (rc <= top) {
        top = rc;
        return;
    }
    r = top;
    i = 0;
    while (i < lim && r < rc) {
        rs[i++] = r;
        r = lay_row(r, (cell_t *)0, 0);
    }
    if (r == rc) {
        rs[i] = r;
        if (i >= trows) top = rs[i - trows + 1];
        return;
    }
    /* curseur loin : on le place en bas d'ecran */
    top = rc;
    for (i = 0; i < trows - 1 && top > 0; i++)
        top = row_start(top - 1);
}

/* Compose tout l'ecran dans scr_sh, sans l'afficher (sert aussi de
   fond aux menus : ui_paint) */
static void compose(void)
{
    pos_t r, L = BLEN();
    int i;

    ensure_visible();
    lay_cur = cur;
    lay_curcol = -1;
    if (has_sel()) {
        lay_sa = sel_a();
        lay_sb = sel_b();
    } else
        lay_sa = lay_sb = 0;

    crow = -1;
    r = top;
    for (i = 0; i < trows; i++) {
        if (r > L) {
            scr_fill(TROW0 + i, TCOL0, TCOLS, ' ', A_TEXT);
            continue;
        }
        r = lay_row(r, scr_sh + (TROW0 + i) * SCOLS + TCOL0, TCOLS);
        if (crow < 0 && lay_curcol >= 0) {
            crow = i;
            ccol = lay_curcol;
        }
    }
#ifdef EDW_CHECK
    if (crow < 0 || curpara != buf_count(0, cur, '\n') + 1 ||
        npara != buf_count(0, L, '\n') + 1 || row_start(top) != top) {
        printf("INCOHERENCE cur=%ld top=%ld crow=%d par=%ld/%ld\n",
               cur, top, crow, curpara, npara);
        exit(3);
    }
#endif
    if (crow < 0) { crow = 0; ccol = 0; }
    mnu_bar(-1, bar_hot);
    draw_frame();
    draw_title();
    draw_scroll();
    draw_status();
}

static void render(void)
{
    compose();
    scr_flush();
    scr_cursor(TROW0 + crow, TCOL0 + ccol);
    scr_shape(insmode);
}

/* ------------------------------------------------------- fichiers */

/* Boite d'erreur : un seul bouton, a valider (Entree, Espace ou Echap) */
static void err_box(char *text)
{
    static char *ok[1] = { "OK" };

    dlg_box("Erreur", text, ok, 1, 0, 0);
    render();                   /* efface la boite meme si des touches attendent */
}

/*
 * NOM.SAV n'existe que si une session s'est terminee anormalement :
 * ED le supprime a chaque enregistrement et quand on abandonne les
 * modifications. A l'ouverture de NOM, on demande donc quoi en faire.
 */
#define S_NONE   0              /* pas de NOM.SAV */
#define S_TAKE   1              /* recuperer le texte de NOM.SAV */
#define S_DROP   2              /* supprimer NOM.SAV */
#define S_CANCEL 3              /* quitter (lancement) ou annuler (Ctrl+O) */

static int sav_choice(char *name, int atlaunch)
{
    static char t[100];
    char sav[90], *b[3], *p, *base;
    int r, nb;

    if (!fio_hassav(name)) return S_NONE;
    fio_savname(name, sav);
    base = sav;
    for (p = sav; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':') base = p + 1;
    strcpy(t, base);
    strcat(t, " existe : la session precedente s'est\n"
              "arretee anormalement.\n\nQue souhaitez-vous faire ?");
    b[0] = "Recuperer";
    if (fio_exists(name)) {
        b[1] = "Supprimer la sauvegarde";
        b[2] = atlaunch ? "Quitter ED" : "Annuler";
        nb = 3;
    } else {                    /* NOM absent : la sauvegarde est la seule copie */
        b[1] = atlaunch ? "Quitter ED" : "Annuler";
        nb = 2;
    }
    r = dlg_box("Erreur", t, b, nb, 0, nb - 1);
    render();
    if (r == 0) return S_TAKE;
    return (nb == 3 && r == 1) ? S_DROP : S_CANCEL;
}

/* Entier non signe en decimal ; rend la fin de la chaine */
static char *utos(unsigned v, char *d)
{
    char t[6];
    int n = 0;

    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}

/* Ctrl+P : a propos (version, mode et occupation memoire) */
static void about_box(void)
{
    static char *ok[1] = { "OK" };
    static char t[240];
    unsigned kc, kh;
    char *q;

    buf_mem(&kc, &kh);
    strcpy(t, "ED version " ED_VERSION "\n\n"
              "Editeur de texte pour MS-DOS, facon EDIT\n"
              "Turbo C 2.0, modele small\n\n"
              "Texte en memoire ");
    strcat(t, buf_where[0] == 'E' ? "paginee (EMS)" : "conventionnelle");
    strcat(t, "\nMemoire utilisee : ");
    q = utos(kc, t + strlen(t));
    if (kh) {
        strcpy(q, " + ");
        q = utos(kh, q + 3);
    }
    strcpy(q, kh ? " Ko (conventionnelle + EMS)" : " Ko (conventionnelle)");
    dlg_box("A propos de ED", t, ok, 1, 0, 0);
    render();
}

/* Le fichier nm existe deja (et ce n'est pas le document) : le remplacer ? */
static int confirm_overwrite(char *nm)
{
    static char *b[2] = { "Oui", "Non" };
    static char t[140];
    int r;

    if (strcmp(nm, fname) == 0 || !fio_exists(nm)) return 1;
    strcpy(t, nm);
    strcat(t, "\nexiste d\202j\205. Voulez-vous le remplacer ?");
    r = dlg_box("Enregistrer sous", t, b, 2, 1, 1);
    render();
    return r == 0;
}

static int do_save(int asname)
{
    char nm[81], old[81];

    strcpy(old, fname);
    if (asname || !fname[0]) {
        if (!fdl_saveas(fname, nm)) {
            render();
            return 0;
        }
        render();
        if (!confirm_overwrite(nm))
            return 0;
        strcpy(fname, nm);
    }
    switch (fio_save(fname)) {
    case FIO_OK:
        break;
    case FIO_VERIFY:
        strcpy(fname, old);
        err_box("Le texte n'a PAS ete enregistre :\n"
                "la relecture du fichier a echoue.\n"
                "L'original est intact.\n\n"
                "Enregistrez-le ailleurs avec Ctrl+Maj+S.");
        return 0;
    default:
        strcpy(fname, old);
        err_box("Le texte n'a PAS ete enregistre :\n"
                "erreur d'ecriture (disque plein ou protege ?).\n\n"
                "Enregistrez-le ailleurs avec Ctrl+Maj+S.");
        return 0;
    }
    dirty = asdirty = 0;
    lastsave = kbd_ticks();
    fio_unsav(fname);                   /* la sauvegarde auto n'a plus lieu d'etre */
    if (strcmp(old, fname) != 0) fio_unsav(old);
    return 1;
}

static int confirm_discard(void)
{
    static char *b[3] = { "Enregistrer", "Ne pas enregistrer", "Annuler" };
    int r;

    if (!dirty) return 1;
    r = dlg_box("Modifications",
                "Le texte a ete modifie depuis le dernier\nenregistrement.\n\nQue souhaitez-vous faire ?",
                b, 3, 0, 2);
    render();
    if (r == 2) return 0;
    if (r == 0) return do_save(0);
    fio_unsav(fname);                   /* modifications abandonnees */
    return 1;
}

/*
 * Rend 1 si le document courant a ete remplace.
 * how : le choix S_* fait par sav_choice() pour ce fichier.
 *   S_TAKE : on charge NOM.SAV sous le nom NOM, marque modifie ; rien
 *            n'est renomme ni supprime : NOM reste intact jusqu'au
 *            prochain enregistrement, qui supprime NOM.SAV.
 *   S_DROP : on supprime NOM.SAV puis on charge NOM.
 */
static int load_file(char *name, int isnew_ok, int how)
{
    char sav[90];
    int r;

    if (how == S_DROP) fio_unsav(name);
    if (how == S_TAKE) {
        fio_savname(name, sav);
        r = fio_load(sav);
    } else
        r = fio_load(name);

    if (r == FIO_NOFILE) {
        if (!isnew_ok) {
            say("Fichier introuvable", 1);
            return 0;
        }
        buf_reset();
        strcpy(fname, name);
        new_doc();
        say("Nouveau fichier", 0);
        return 1;
    }
    strcpy(fname, name);
    new_doc();
    if (how == S_TAKE) dirty = 1;       /* different du fichier sur disque */
    if (r == FIO_NOMEM || r == FIO_ERR) {
        fname[0] = 0;           /* ne pas ecraser l'original par un texte tronque */
        dirty = asdirty = 1;
        if (r == FIO_NOMEM)
            err_box("Le fichier est trop grand pour la memoire :\n"
                    "seul son debut a ete charge.\n\n"
                    "Enregistrez-le sous un autre nom (Ctrl+Maj+S)\n"
                    "pour ne pas ecraser l'original.");
        else
            err_box("Erreur de lecture : le fichier n'a pas ete\n"
                    "lu en entier.\n\n"
                    "Enregistrez le texte sous un autre nom (Ctrl+Maj+S)\n"
                    "pour ne pas ecraser l'original.");
    }
    return 1;
}

/* Les n octets en p forment-ils un mot entier ? */
static int whole_word(pos_t p, int n)
{
    return (p == 0 || !isword(buf_at(p - 1))) &&
           (p + n >= BLEN() || !isword(buf_at(p + n)));
}

/* Occurrence de findstr a partir de from, selon les options ; NOPOS si aucune */
static pos_t search(pos_t from)
{
    pos_t r;
    int n = strlen(findstr);

    for (;;) {
        r = buf_search(from, findstr, n, f_case);
        if (r == NOPOS || !f_word || whole_word(r, n)) return r;
        from = r + 1;
    }
}

/* Selectionne l'occurrence trouvee en r */
static void select_at(pos_t r, int n)
{
    anchor = NOPOS;
    set_cur(r);
    anchor = r;
    set_cur(r + n);
}

/* Texte propose dans les boites : la selection si elle est courte et
   sur une seule ligne, sinon le mot sous le curseur, sinon le dernier */
static void guess_find(void)
{
    pos_t a, b, p;
    int n = 0;

    if (has_sel()) {
        a = sel_a();
        b = sel_b();
    } else {
        a = cur;
        while (a > 0 && isword(buf_at(a - 1))) a--;
        b = a;
        while (b < BLEN() && isword(buf_at(b))) b++;
    }
    if (b <= a || b - a >= (pos_t)sizeof(findstr)) return;
    for (p = a; p < b; p++)
        if (buf_at(p) == '\n') return;
    for (p = a; p < b; p++)
        findstr[n++] = (char)buf_at(p);
    findstr[n] = 0;
}

static struct dctl fctl[10];

static void fset(int i, int type, int row, int col, int w, char *text)
{
    struct dctl *c = fctl + i;

    memset(c, 0, sizeof(*c));
    c->type = type;
    c->row = row;
    c->col = col;
    c->w = w;
    c->text = text;
}

/*
 * Boite Chercher (rep = 0) ou Remplacer (rep = 1), comme dans EDIT.
 * Rend l'indice du bouton choisi : Chercher : 0 = OK ; Remplacer :
 * 0 = Chercher et verifier, 1 = Tout remplacer ; -1 = Annuler.
 */
static int find_box(int rep)
{
    struct dlg d;
    int r, i = 0, cb;

    guess_find();
    memset(&d, 0, sizeof(d));
    d.title = rep ? "Remplacer" : "Chercher";
    d.c = fctl;
    d.w = rep ? 72 : 66;
    fset(i++, DC_TEXT, 2, 2, 0, "Texte \205 chercher :");
    fset(i, DC_EDIT, 2, 23, d.w - 27, 0);
    fctl[i].buf = findstr;
    fctl[i++].max = sizeof(findstr) - 1;
    if (rep) {
        fset(i++, DC_TEXT, 5, 2, 0, "Remplacer par     :");
        fset(i, DC_EDIT, 5, 23, d.w - 27, 0);
        fctl[i].buf = repstr;
        fctl[i++].max = sizeof(repstr) - 1;
    }
    cb = rep ? 8 : 5;
    fset(i, DC_CHECK, cb, 4, 0, "Diff\202rencier Majuscules/minuscules");
    fctl[i++].val = f_case;
    fset(i, DC_CHECK, cb, d.w - 20, 0, "Mot entier");
    fctl[i++].val = f_word;
    d.sep = cb + 2;
    d.h = d.sep + 3;
    if (rep) {
        fset(i++, DC_BTN, 0, 0, 0, "Chercher et v\202rifier");
        fset(i++, DC_BTN, 0, 0, 0, "Tout remplacer");
    } else
        fset(i++, DC_BTN, 0, 0, 0, "OK");
    fset(i++, DC_BTN, 0, 0, 0, "Annuler");
    d.nc = i;
    d.def = rep ? i - 3 : i - 2;
    d.cancel = i - 1;
    d.focus = 1;
    r = dlg_run(&d);
    render();
    if (r == d.cancel || !findstr[0]) return -1;
    f_case = fctl[rep ? 4 : 2].val;
    f_word = fctl[rep ? 5 : 3].val;
    return r - d.def;
}

/* Chercher (again = 0 : boite d'abord) */
static void do_find(int again)
{
    pos_t start, r;

    if ((!again || !findstr[0]) && find_box(0) < 0)
        return;
    start = has_sel() ? sel_a() + 1 : cur;
    r = search(start);
    if (r == NOPOS) {
        r = search(0);
        if (r != NOPOS) say("Recherche reprise au d\202but", 0);
    }
    if (r == NOPOS) {
        say("Texte introuvable", 0);
        return;
    }
    select_at(r, strlen(findstr));
}

/* Insere n octets au curseur, sans memoriser pour l'annulation */
static int ins_raw(char *t, int n)
{
    int i;

    while (n > 0 && !buf_ins(cur, t, n))
        if (!hist_yield()) {
            say("Memoire pleine", 1);
            return 0;
        }
    if (cur < top) top += n;
    cur += n;
    for (i = 0; i < n; i++)
        if (t[i] == '\n') { npara++; curpara++; }
    dirty = asdirty = 1;
    neednorm = 1;
    return 1;
}

/*
 * Remplace les occurrences comprises entre a et b (b : fin de la
 * derniere) par repstr. Une seule modification pour l'annulation :
 * le texte de [a, b) avant, et le meme passage apres. ask : demander
 * pour chacune (Remplacer / Ignorer / Annuler). Rend le nombre de
 * remplacements ; *stop : Annuler choisi.
 */
static long replace_range(pos_t a, pos_t b, int ask, int *stop)
{
    static char *btn[3] = { "Remplacer", "Ignorer", "Annuler" };
    int n = strlen(findstr), rl = strlen(repstr), ch;
    long count = 0;
    pos_t r = a;

    *stop = 0;
    u_begin(a, b, R_NONE);
    while ((r = search(r)) != NOPOS && r + n <= b) {
        if (ask) {
            select_at(r, n);
            render();
            dlg_avoid = TROW0 + crow;
            ch = dlg_box("Remplacer", "Remplacer cette occurrence ?", btn, 3, 0, 2);
            dlg_avoid = -1;
            if (ch == 2) { *stop = 1; break; }
            if (ch == 1) { r += n; continue; }
        }
        del_range(r, r + n);
        if (!ins_raw(repstr, rl)) { *stop = 1; break; }
        b += rl - n;
        r += rl;
        count++;
    }
    anchor = NOPOS;
    if (u_have) {
        if (count == 0)
            u_forget();
        else
            while (!st_set(ST_UINS, a, b))
                if (!hist_yield()) {
                    u_fail();
                    break;
                }
    }
    return count;
}

static void do_replace(void)
{
    static char t[60];
    int how, stop, n;
    pos_t first, last, r, start;
    long count;

    how = find_box(1);
    if (how < 0) return;
    n = strlen(findstr);
    if (how == 1) {                     /* tout remplacer */
        first = search(0);
        if (first == NOPOS) {
            say("Texte introuvable", 0);
            return;
        }
        for (r = first; r != NOPOS; r = search(r + n))
            last = r;
        count = replace_range(first, last + n, 0, &stop);
    } else {                            /* chercher et verifier, a partir */
        start = has_sel() ? sel_a() : cur;  /* du curseur, puis du debut */
        count = 0;
        if ((r = search(start)) != NOPOS) {
            for (last = r; (r = search(last + n)) != NOPOS; )
                last = r;
            count = replace_range(search(start), last + n, 1, &stop);
        } else
            stop = 0;
        if (!stop && start > 0 && (r = search(0)) != NOPOS && r + n <= start) {
            for (last = r; (r = search(last + n)) != NOPOS && r + n <= start; )
                last = r;
            count += replace_range(search(0), last + n, 1, &stop);
        }
        if (count == 0 && !stop && search(0) == NOPOS) {
            say("Texte introuvable", 0);
            return;
        }
    }
    utos((unsigned)(count > 65535L ? 65535L : count), t);
    strcat(t, count > 1 ? " remplacements" : " remplacement");
    say(t, 0);
}

/* ------------------------------------------------------------ zoom */

/* Hauteurs d'ecran possibles (repris de CODE) */
static int heights[] = { 25, 28, 30, 34, 50 };
#define NH ((int)(sizeof(heights) / sizeof(heights[0])))

/* La hauteur n, ou 25 si elle n'existe pas */
static int height_ok(int n)
{
    int i;

    for (i = 0; i < NH; i++)
        if (heights[i] == n) return n;
    return 25;
}

/* Cran suivant (d = 1 : caracteres plus petits, plus de lignes) ou
   precedent (-1) ; retenu dans ED.CFG */
static void do_zoom(int d)
{
    static char m[40];
    int i = 0;

    while (i < NH - 1 && heights[i] != SROWS) i++;
    i += d;
    if (i < 0 || i >= NH || !scr_vga()) return;
    scr_lines(heights[i]);
    trows = TROWS;
    utos((unsigned)SROWS, m);
    if (cfg_set("lines", m)) {
        strcat(m, " lignes");
        say(m, 0);
    } else
        say("R\202glage non enregistr\202 : impossible d'\202crire ED.CFG", 1);
}

/* ---------------------------------------------------- aide : clavier */

static char *keys_txt[] = {
    "FICHIER",
    "  Ctrl+N               Nouveau",
    "  Ctrl+O               Ouvrir",
    "  Ctrl+S               Enregistrer",
    "  Maj+Ctrl+S           Enregistrer sous",
    "  Ctrl+Q               Quitter",
    "",
    "EDITION",
    "  Ctrl+Z               Annuler",
    "  Ctrl+Y, Maj+Ctrl+Z   Refaire",
    "  Ctrl+X               Couper",
    "  Ctrl+C               Copier",
    "  Ctrl+V               Coller",
    "  Suppr                Effacer (la s\202lection)",
    "  Ctrl+A               Tout s\202lectionner",
    "  Inser                Insertion / remplacement",
    "",
    "AFFICHAGE",
    "  Ctrl+-               Zoom arri\212re (plus de lignes)",
    "  Maj+Ctrl+-           Zoom avant (moins de lignes)",
    "",
    "RECHERCHE",
    "  Ctrl+F               Chercher",
    "  Ctrl+G, F3           Poursuivre la recherche",
    "  Ctrl+H               Remplacer",
    "",
    "DEPLACEMENTS (Maj en plus : s\202lection)",
    "  Fl\212ches             Caract\212re, rang\202e",
    "  Ctrl+Gauche/Droite   Mot pr\202c\202dent / suivant",
    "  Ctrl+Haut/Bas        Paragraphe pr\202c\202dent / suivant",
    "  D\202but, Fin           D\202but / fin de la rang\202e",
    "  PgPrec, PgSuiv       Page pr\202c\202dente / suivante",
    "  Ctrl+D\202but, Ctrl+Fin D\202but / fin du texte",
    "  Echap                Annule la s\202lection",
    "",
    "EFFACEMENT",
    "  Retour arri\212re, Suppr Caract\212re (ou s\202lection)",
    "  Ctrl+Retour arri\212re   Mot pr\202c\202dent",
    "  Ctrl+Suppr           Mot suivant",
    "",
    "MENUS ET AIDE",
    "  Alt, F10             Active la barre de menus",
    "  Alt+F, E, H, R, A    Ouvre un menu",
    "  F1                   Cette liste",
    "  Ctrl+P               A propos de ED"
};

static void keys_box(void)
{
    struct dlg d;
    struct dctl c[2];

    memset(&d, 0, sizeof(d));
    memset(c, 0, sizeof(c));
    c[0].type = DC_LIST;
    c[0].row = 1;
    c[0].col = 2;
    c[0].w = 58;
    c[0].h = 17;
    c[0].item = keys_txt;
    c[0].n = sizeof(keys_txt) / sizeof(keys_txt[0]);
    c[0].cols = 1;
    c[0].ro = 1;
    c[1].type = DC_BTN;
    c[1].text = "OK";
    d.title = "Clavier";
    d.w = 62;
    d.h = 21;
    d.sep = 18;
    d.c = c;
    d.nc = 2;
    d.def = 1;
    d.cancel = 1;
    d.focus = 0;
    dlg_run(&d);
    render();
}

/* -------------------------------------------------- presse-papiers */

static int do_copy(void)
{
    pos_t a, b;

    if (!has_sel()) {
        say("Aucune selection", 0);
        return 0;
    }
    a = sel_a();
    b = sel_b();
    while (!buf_setclip(a, b))
        if (!hist_yield()) {
            say("Memoire insuffisante pour copier", 1);
            return 0;
        }
    clipnl = buf_count(a, b, '\n');
    return 1;
}

static void do_paste(void)
{
    pos_t done;
    int hadsel = has_sel();

    if (buf_cliplen() == 0) return;
    if (hadsel) {
        u_begin(sel_a(), sel_b(), R_NONE);
        del_sel();
    } else
        u_begin(cur, cur, R_NONE);
    done = ins_store(ST_CLIP, clipnl);
    if (done == 0) {
        if (!hadsel) u_forget();        /* rien n'a change */
    } else if (u_have) {
        while (!st_copy(ST_UINS, ST_CLIP, done))
            if (!hist_yield()) {
                u_fail();
                break;
            }
    }
}

/* ---------------------------------------------- sauvegarde automatique */

/*
 * Pas de processus en arriere-plan sous DOS : on regarde l'horloge du
 * BIOS pendant l'attente du clavier et apres chaque touche. Une minute
 * apres la derniere sauvegarde, on enregistre dans NOM.SAV des que
 * l'utilisateur marque une pause de 2 s, ou au bout de 2 minutes s'il
 * tape sans arret. NOM et NOM.BAK ne sont pas touches.
 */
static int autosave_due(int idle)
{
    unsigned long now = kbd_ticks();

    if (!asdirty) return 0;
    if (now < lastsave || now < lastkey) {  /* minuit : on repart */
        lastsave = lastkey = now;
        return 0;
    }
    if (now - lastsave >= T_FORCE) return 1;
    return idle && now - lastsave >= T_AUTO && now - lastkey >= T_PAUSE;
}

/*
 * Silencieuse tant qu'elle marche. Si elle echoue, une boite le dit
 * une seule fois : on reessaie chaque minute sans redire, jusqu'au
 * prochain succes.
 */
static void autosave(void)
{
    lastsave = kbd_ticks();
    if (fio_autosave(fname) == FIO_OK) {
        asdirty = 0;
        as_failed = 0;
    } else if (!as_failed) {
        as_failed = 1;
        err_box("La sauvegarde automatique a echoue.\n"
                "Votre texte n'est plus protege en cas de panne.\n\n"
                "Enregistrez-le ailleurs avec Ctrl+Maj+S.");
    }
}

/* -------------------------------------------------------- commandes */

/* Commande disponible ? (les autres sont grisees dans les menus) */
static int cmd_ok(int cmd)
{
    switch (cmd) {
    case C_CUT:
    case C_COPY:
    case C_CLEAR:    return has_sel();
    case C_PASTE:    return buf_cliplen() > 0;
    case C_FINDNEXT: return findstr[0] != 0;
    case C_ZOOMOUT:  return scr_vga() && SROWS < MAXROWS;
    case C_ZOOMIN:   return SROWS > 25;
    case C_UNDO:     return (u_have && !u_undone) || jn_len(ST_JRN) > 0;
    case C_REDO:     return (u_have && u_undone) || jn_len(ST_RED) > 0;
    }
    return cmd != C_NONE;
}

static void do_open(void)
{
    char nm[81];
    int how;

    /* le nom d'abord, puis NOM.SAV, puis le sort du texte en cours :
       Annuler ne doit rien avoir touche */
    if (!fdl_open(nm)) {
        render();
        return;
    }
    render();
    how = sav_choice(nm, 0);
    if (how != S_CANCEL && confirm_discard())
        load_file(nm, 0, how);
}

static void handle(int k, int shift)
{
    int cmd = key_cmd(k), keepgoal = 0, m;
    pos_t p;

    u_keep = 0;
    if ((m = mnu_alt(k)) >= 0 || cmd == C_MENU) {
        cmd = mnu_run(m);                   /* menus : la commande choisie */
        shift = 0;
        render();
        if (cmd == C_NONE) {
            u_keep = u_run != R_NONE;       /* le groupe de frappe continue */
            return;
        }
    }
    if (cmd == C_ZOOMOUT && shift) cmd = C_ZOOMIN;  /* Maj+Ctrl+- */
    switch (cmd) {
    case C_NONE:
        if (k >= 32 && k < 256 && k != 127) type_char(k);
        break;
    case C_LEFT:
        if (!shift && has_sel()) { p = sel_a(); anchor = NOPOS; set_cur(p); }
        else move_to(cur ? cur - 1 : 0, shift);
        break;
    case C_RIGHT:
        if (!shift && has_sel()) { p = sel_b(); anchor = NOPOS; set_cur(p); }
        else move_to(cur + 1, shift);
        break;
    case C_UP:       line_up(shift);   keepgoal = 1; break;
    case C_DOWN:     line_down(shift); keepgoal = 1; break;
    case C_PGUP:     page_up(shift);   keepgoal = 1; break;
    case C_PGDN:     page_down(shift); keepgoal = 1; break;
    case C_HOME:     move_to(row_start(cur), shift); break;
    case C_END:      move_to(row_end(cur), shift); break;
    case C_TOP:      move_to(0, shift); break;
    case C_BOTTOM:   move_to(BLEN(), shift); break;
    case C_WLEFT:    move_to(word_left(cur), shift); break;
    case C_WRIGHT:   move_to(word_right(cur), shift); break;
    case C_PARUP:    move_to(para_up(cur), shift); break;
    case C_PARDOWN:  move_to(para_down(cur), shift); break;
    case C_BKSP:
        if (has_sel()) del_sel_rec();
        else if (cur > 0) bksp_char();
        break;
    case C_DEL:
        if (has_sel()) del_sel_rec();
        else if (cur < BLEN()) del_char();
        break;
    case C_CLEAR:    del_sel_rec(); break;
    case C_WBKSP:
        if (has_sel()) del_sel_rec();
        else del_rec(word_left(cur), cur);
        break;
    case C_WDEL:
        if (has_sel()) del_sel_rec();
        else del_rec(cur, word_right(cur));
        break;
    case C_ENTER:    type_char('\n'); break;
    case C_TAB:      type_char('\t'); break;
    case C_INS:      insmode = !insmode; break;
    case C_ESC:      anchor = NOPOS; break;
    case C_SELALL:   anchor = 0; set_cur(BLEN()); break;
    case C_COPY:     do_copy(); break;
    case C_CUT:      if (do_copy()) del_sel_rec(); break;
    case C_PASTE:    do_paste(); break;
    case C_FIND:     do_find(0); break;
    case C_FINDNEXT: do_find(1); break;
    case C_REPLACE:  do_replace(); break;
    case C_SAVE:     do_save(shift); break;     /* Maj : enregistrer sous */
    case C_SAVEAS:   do_save(1); break;
    case C_OPEN:     do_open(); break;
    case C_NEW:
        if (confirm_discard()) {
            buf_reset();
            fname[0] = 0;
            new_doc();
        }
        break;
    case C_QUIT:
        if (confirm_discard()) quit = 1;
        break;
    case C_UNDO:     do_undo(shift); break;     /* Maj : refaire */
    case C_REDO:     do_undo(1); break;
    case C_KEYS:     keys_box(); break;
    case C_ABOUT:    about_box(); break;
    case C_ZOOMOUT:  do_zoom(1); break;
    case C_ZOOMIN:   do_zoom(-1); break;
    }
    if (!keepgoal) goal = -1;
    if (!u_keep) u_run = R_NONE;        /* le groupe de frappe est clos */
}

static void usage(void)
{
    puts("ED version " ED_VERSION " - editeur de texte avec retour automatique a la ligne");
    puts("Usage : ED [fichier]");
    puts("Limites :");
    puts("    - environ 500ko en m‚moire conventionnelle");
    puts("    - 8Mo en memoire paginee (HIMEM.SYS /NUMHANDLES=128)");
    puts("    - Prevoir environ trois fois la taille du texte en memoire");
    puts("");
    puts("Dans ED : Alt ou F10 pour les menus, F1 pour la liste des touches.");
}

int main(int argc, char *argv[])
{
    int i, k, shift, oldbrk, how;
    char *file = 0, *a;
    static char full[81];
    char tmp[8];

    for (i = 1; i < argc; i++) {
        a = argv[i];
        if (a[0] == '/' || a[0] == '-') {
            usage();
            return 0;
        } else
            file = a;
    }
    if (file && strlen(file) > 79) {
        puts("ED : nom de fichier trop long.");
        return 1;
    }
    if (!buf_init()) {
        puts("ED : memoire insuffisante.");
        return 1;
    }
    kbd_init();
    cfg_init(argv[0]);
    if (cfg_get("lines", tmp, sizeof(tmp)))
        scr_h = height_ok(atoi(tmp));
    if (!scr_init()) {
        puts("ED : mode video non gere.");
        buf_done();
        return 1;
    }
    trows = TROWS;
    lay_w = LAYW;
    ui_paint = compose;
    mnu_enabled = cmd_ok;
    fdl_init();

    ctrlbrk(on_break);
    harderr(on_crit);
    oldbrk = getcbrk();
    setcbrk(0);

    fname[0] = 0;
    msg = 0;
    if (file) {                         /* nom complet : le repertoire */
        fdl_full(file, full);           /* affiche par les boites peut changer */
        file = full;
    }
    compose();                          /* fond des boites du demarrage */
    how = sav_choice(file ? file : "", 1);
    if (how == S_CANCEL)
        quit = 1;
    else if (file || how == S_TAKE)
        load_file(file ? file : "", 1, how);
    else {
        if (how == S_DROP) fio_unsav("");
        new_doc();
    }

    while (!quit) {
        k = 0;
        if (!kbd_pending()) {
            render();
            while (!kbd_pending()) {    /* attente du clavier (HLT) */
                if (kbd_alttap()) {     /* Alt seul : la barre de menus */
                    k = K_ALTTAP;
                    break;
                }
                if (kbd_altdown() != bar_hot) { /* Alt enfonce ou relache : */
                    bar_hot = kbd_altdown();    /* les lettres d'acces */
                    render();                   /* s'allument ou s'eteignent */
                }
                if (autosave_due(1)) {
                    autosave();
                    render();
                }
                if (msg && !msg_warn && kbd_ticks() - msg_t >= T_MSG) {
                    msg = 0;            /* l'information a assez dure */
                    render();
                }
                kbd_idle();
            }
        }
        bar_hot = 0;
        if (k) shift = 0;
        else k = kbd_get(&shift);
        lastkey = kbd_ticks();
        msg = 0;
        handle(k, shift);
        if (autosave_due(0))            /* frappe continue : 2 min maxi */
            autosave();
    }

    scr_done();
    setcbrk(oldbrk);
    buf_done();
    return 0;
}
