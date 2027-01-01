/*
 * Zorro - Compare and Sync Folders: the folders of the two panes side by
 * side, what differs, and making them the same.
 *
 * The comparing goes on in slices from the window's own loop, so the
 * window can be used (and closed) all the time. A folder that is on one
 * side only is one row: it is copied or deleted whole. The copying is an
 * ordinary file job (fileops_sync), in the background with its progress in
 * the status bar.
 *
 * Which is newer: by date, 2 seconds are let pass (disks from PCs count in
 * twos). A server gives what it receives a date of its own, so there two
 * files of the same size count as the same.
 */
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <libraries/gadtools.h>
#include <reaction/reaction_macros.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/checkbox.h>
#include <proto/label.h>
#include <proto/listbrowser.h>
#include <gadgets/listbrowser.h>
#include <gadgets/checkbox.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "zorro.h"
#include "fileops.h"
#include "net.h"

#define ITEMS_MAX   10000
#define CMPBUF      32768

enum { ST_LEFT, ST_RIGHT, ST_LNEW, ST_RNEW, ST_DIFF, ST_KIND, ST_COUNT };
enum { ACT_NONE, ACT_LR, ACT_RL, ACT_DELL, ACT_DELR };
enum { MODE_RIGHT, MODE_LEFT, MODE_BOTH, MODE_MRIGHT, MODE_MLEFT, MODE_COUNT };

typedef struct {
    char  *rel;                 /* below both folders */
    UBYTE  state, act, dir;
    char  *txt[2];              /* size and date, "" if not there */
} Item;

struct Sub {
    struct MinNode node;
    char rel[1];
};

typedef struct {
    char   root[2][ZPATH_MAX];
    ZRemote *rem[2];            /* the panes' connections */
    ULONG  relmax;              /* longest rel that makes a whole path on both sides */
    BOOL   sub, contents, trust;    /* trust: both sides keep the dates of copies (not FTP) */
    APTR   pool;
    struct MinList todo;
    Item  *it;
    ULONG  n, cap, same, folders, unread;
    BOOL   full, done;
    /* two files being read to see if they are the same */
    struct Pending {
        char  *rel;
        ZEntry a, b;
    } *pend;
    ULONG  npend, pcap;
    BPTR   fh[2];
    UBYTE *buf[2];
} Cmp;

/* ------------------------------------------------------------------ */

static void full_path(Cmp *c, int side, const char *rel, char *out, ULONG len)
{
    if (rel[0])
        path_join(out, len, c->root[side], rel);
    else
        xstrlcpy(out, c->root[side], len);
}

static void add_dir(Cmp *c, const char *rel)
{
    struct Sub *s = AllocPooled(c->pool, sizeof(*s) + strlen(rel));
    if (s) {
        strcpy(s->rel, rel);
        AddTail((struct List *)&c->todo, (struct Node *)s);
    } else
        c->unread++;
}

static void close_files(Cmp *c)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (c->fh[i])
            Close(c->fh[i]);
        c->fh[i] = 0;
    }
}

static void cmp_free(Cmp *c)
{
    int i;
    close_files(c);
    for (i = 0; i < 2; i++) {
        if (c->buf[i])
            FreeVec(c->buf[i]);
        c->buf[i] = NULL;
    }
    if (c->it) FreeVec(c->it);
    if (c->pend) FreeVec(c->pend);
    if (c->pool) DeletePool(c->pool);
    c->it = NULL;
    c->pend = NULL;
    c->pool = NULL;
    c->n = c->cap = c->npend = c->pcap = 0;
}

static BOOL cmp_start(Cmp *c, BOOL sub, BOOL contents)
{
    int i;
    cmp_free(c);
    c->sub = sub;
    c->trust = !(c->rem[0] && c->rem[0]->ftp) && !(c->rem[1] && c->rem[1]->ftp);
    c->contents = contents && !c->rem[0] && !c->rem[1];
    c->same = c->folders = c->unread = 0;
    c->full = c->done = FALSE;
    NewList((struct List *)&c->todo);
    if (!(c->pool = CreatePool(MEMF_ANY, 16384, 4096)))
        return FALSE;
    if (c->contents)
        for (i = 0; i < 2; i++)
            if (!(c->buf[i] = AllocVec(CMPBUF, MEMF_ANY)))
                return FALSE;
    add_dir(c, "");
    return TRUE;
}

/* room for one more in an AllocVec'd array */
static BOOL grow(void **v, ULONG n, ULONG *cap, ULONG size)
{
    void *nv;
    ULONG nc;
    if (n < *cap)
        return TRUE;
    nc = *cap ? *cap * 2 : 64;
    if (!(nv = AllocVec(nc * size, MEMF_ANY)))
        return FALSE;
    if (*v) {
        CopyMem(*v, nv, n * size);
        FreeVec(*v);
    }
    *v = nv;
    *cap = nc;
    return TRUE;
}

static char *side_text(Cmp *c, const ZEntry *e)
{
    char t[64];
    if (!e)
        return "";
    if (e->dtype > 0)
        snprintf(t, sizeof(t), "folder");
    else
        snprintf(t, sizeof(t), "%s  %s", e->sizetxt, e->datetxt);
    return (char *)pool_strdup(c->pool, t);
}

static void add_item(Cmp *c, const char *rel, int state, const ZEntry *a, const ZEntry *b)
{
    Item *i;
    if (c->n >= ITEMS_MAX || !grow((void **)&c->it, c->n, &c->cap, sizeof(Item))) {
        c->full = TRUE;
        return;
    }
    i = &c->it[c->n];
    memset(i, 0, sizeof(*i));
    i->state = state;
    i->dir = (a ? a : b)->dtype > 0;
    i->rel = (char *)pool_strdup(c->pool, rel);
    i->txt[0] = side_text(c, a);
    i->txt[1] = side_text(c, b);
    if (i->rel && i->txt[0] && i->txt[1])
        c->n++;
    else
        c->full = TRUE;
}

static LONG secs(const struct DateStamp *d)
{
    return d->ds_Days * 86400 + d->ds_Minute * 60 + d->ds_Tick / TICKS_PER_SECOND;
}

/* two files with different dates (or that must be): which way? */
static int by_date(const ZEntry *a, const ZEntry *b)
{
    LONG d = secs(&a->date) - secs(&b->date);
    return d > 2 ? ST_LNEW : d < -2 ? ST_RNEW : ST_DIFF;
}

/* one hour apart: with a server that is summer time, not a change */
static BOOL hour_off(const ZEntry *a, const ZEntry *b)
{
    LONG d = secs(&a->date) - secs(&b->date);
    if (d < 0)
        d = -d;
    return d >= 3598 && d <= 3602;
}

static void both(Cmp *c, const char *rel, const ZEntry *a, const ZEntry *b)
{
    BOOL da = a->dtype > 0, db = b->dtype > 0;
    int st;
    if (da != db) {
        add_item(c, rel, ST_KIND, a, b);
        return;
    }
    if (da) {
        /* links are not followed: they can make loops */
        if (c->sub && !((a->flags | b->flags) & ZEF_LINK))
            add_dir(c, rel);
        return;
    }
    st = by_date(a, b);
    if (a->size == b->size) {
        if (c->contents) {
            if (!a->size) {
                c->same++;
                return;
            }
            if (!grow((void **)&c->pend, c->npend, &c->pcap, sizeof(struct Pending))) {
                c->full = TRUE;
                return;
            }
            c->pend[c->npend].rel = (char *)pool_strdup(c->pool, rel);
            c->pend[c->npend].a = *a;
            c->pend[c->npend].b = *b;
            /* their texts live in a listing that goes away */
            c->pend[c->npend].a.sizetxt = c->pend[c->npend].b.sizetxt = pool_strdup(c->pool, (char *)a->sizetxt);
            c->pend[c->npend].a.datetxt = pool_strdup(c->pool, (char *)a->datetxt);
            c->pend[c->npend].b.datetxt = pool_strdup(c->pool, (char *)b->datetxt);
            if (c->pend[c->npend].rel && c->pend[c->npend].a.sizetxt &&
                c->pend[c->npend].a.datetxt && c->pend[c->npend].b.datetxt)
                c->npend++;
            else
                c->unread++;
            return;
        }
        if (!c->trust || st == ST_DIFF || !a->date.ds_Days || !b->date.ds_Days ||
            ((c->rem[0] || c->rem[1]) && hour_off(a, b))) {
            c->same++;
            return;
        }
    }
    add_item(c, rel, st, a, b);
}

static int by_name(const void *x, const void *y)
{
    return Stricmp((*(ZEntry *const *)x)->name, (*(ZEntry *const *)y)->name);
}

static BOOL list_side(Cmp *c, int side, const char *rel, ZListing *l)
{
    char p[ZPATH_MAX];
    LONG err;
    full_path(c, side, rel, p, sizeof(p));
    if (c->rem[side]) {
        ZUrl u;
        if (!url_parse(p, &u))
            return FALSE;
        err = rem_list(c->rem[side], u.path, l);
    } else
        err = listing_read(l, p);
    if (err)
        return FALSE;
    if (l->count)
        qsort(l->ent, l->count, sizeof(ZEntry *), by_name);
    return TRUE;
}

static void compare_dir(Cmp *c, const char *rel)
{
    ZListing l[2];
    ULONG i = 0, j = 0;
    char r[ZPATH_MAX];
    listing_init(&l[0]);
    listing_init(&l[1]);
    c->folders++;
    if (!list_side(c, 0, rel, &l[0]) || !list_side(c, 1, rel, &l[1])) {
        /* never take a folder that could not be read for an empty one */
        c->unread++;
        goto out;
    }
    while ((i < l[0].count || j < l[1].count) && !c->full) {
        ZEntry *a = i < l[0].count ? l[0].ent[i] : NULL;
        ZEntry *b = j < l[1].count ? l[1].ent[j] : NULL;
        ZEntry *e;
        int d = !a ? 1 : !b ? -1 : Stricmp(a->name, b->name);
        if (d < 0) { b = NULL; i++; }
        else if (d > 0) { a = NULL; j++; }
        else { i++; j++; }
        e = a ? a : b;
        if (!strcmp((char *)e->name, ".") || !strcmp((char *)e->name, ".."))
            continue;
        if (strlen(rel) + strlen((char *)e->name) + 1 > c->relmax) {
            c->unread++;
            continue;
        }
        if (rel[0])
            snprintf(r, sizeof(r), "%s/%s", rel, e->name);
        else
            xstrlcpy(r, (char *)e->name, sizeof(r));
        if (a && b)
            both(c, r, a, b);
        else if (c->sub || e->dtype < 0)
            add_item(c, r, a ? ST_LEFT : ST_RIGHT, a, b);
    }
out:
    listing_free(&l[0]);
    listing_free(&l[1]);
}

/* read on in the files being compared */
static void compare_files(Cmp *c)
{
    struct Pending *p = &c->pend[c->npend - 1];
    LONG n[2];
    int i;
    if (!c->fh[0]) {
        char f[ZPATH_MAX];
        for (i = 0; i < 2; i++) {
            full_path(c, i, p->rel, f, sizeof(f));
            c->fh[i] = Open((STRPTR)f, MODE_OLDFILE);
        }
        if (!c->fh[0] || !c->fh[1]) {
            close_files(c);
            c->unread++;
            c->npend--;
            return;
        }
    }
    for (i = 0; i < 2; i++)
        n[i] = Read(c->fh[i], c->buf[i], CMPBUF);
    if (n[0] < 0 || n[1] < 0)
        c->unread++;
    else if (n[0] != n[1] || memcmp(c->buf[0], c->buf[1], n[0]))
        add_item(c, p->rel, by_date(&p->a, &p->b), &p->a, &p->b);
    else if (n[0] == CMPBUF)
        return;                         /* the same so far */
    else
        c->same++;
    close_files(c);
    c->npend--;
}

/* go on for about ms milliseconds; TRUE while there is more */
static BOOL cmp_step(Cmp *c, ULONG ms)
{
    ULONG t0 = zmillis();
    if (c->done)
        return FALSE;
    do {
        struct Sub *s;
        if (c->npend)
            compare_files(c);
        else if (!c->full && (s = (struct Sub *)RemHead((struct List *)&c->todo)))
            compare_dir(c, s->rel);
        else {
            c->done = TRUE;
            return FALSE;
        }
    } while (zmillis() - t0 < ms);
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* what to do                                                          */

static const UBYTE plans[MODE_COUNT][ST_COUNT] = {
    /*            LEFT      RIGHT     LNEW     RNEW     DIFF      KIND */
    /* right  */ { ACT_LR,   ACT_NONE, ACT_LR,  ACT_NONE, ACT_LR,   ACT_NONE },
    /* left   */ { ACT_NONE, ACT_RL,   ACT_NONE, ACT_RL,  ACT_RL,   ACT_NONE },
    /* both   */ { ACT_LR,   ACT_RL,   ACT_LR,  ACT_RL,   ACT_NONE, ACT_NONE },
    /* mirror */ { ACT_LR,   ACT_DELR, ACT_LR,  ACT_LR,   ACT_LR,   ACT_NONE },
    /* mirror */ { ACT_DELL, ACT_RL,   ACT_RL,  ACT_RL,   ACT_RL,   ACT_NONE },
};

static void plan(Cmp *c, int mode)
{
    ULONG i;
    for (i = 0; i < c->n; i++)
        c->it[i].act = plans[mode][c->it[i].state];
}

/* the next thing that can be done with this one */
static void next_act(Item *i)
{
    static const UBYTE l[] = { ACT_LR, ACT_DELL, ACT_NONE }, r[] = { ACT_RL, ACT_DELR, ACT_NONE },
                       b[] = { ACT_LR, ACT_RL, ACT_NONE };
    const UBYTE *v = i->state == ST_LEFT ? l : i->state == ST_RIGHT ? r : b;
    int k;
    if (i->state == ST_KIND)
        return;
    for (k = 0; k < 3 && v[k] != i->act; k++)
        ;
    i->act = v[(k + 1) % 3];
}

static const char *act_text(int act)
{
    static const char *t[] = { "  -", "-->", "<--", "del", "del" };
    return t[act];
}

/* copies to the right and to the left, and deletions on both sides */
static void tally(Cmp *c, ULONG *v)
{
    ULONG i;
    memset(v, 0, 5 * sizeof(ULONG));
    for (i = 0; i < c->n; i++)
        v[c->it[i].act]++;
}

/* hand the plan to a file job */
static BOOL start(Cmp *c)
{
    char **src, **dst;
    ULONG v[5], n, i, k = 0;
    int pass;
    tally(c, v);
    n = c->n - v[ACT_NONE];
    if (!n)
        return FALSE;
    src = AllocVec(n * sizeof(char *), MEMF_ANY | MEMF_CLEAR);
    dst = AllocVec(n * sizeof(char *), MEMF_ANY | MEMF_CLEAR);
    /* the copies first: a full disk stops it before anything is deleted */
    for (pass = 0; pass < 2 && src && dst; pass++)
        for (i = 0; i < c->n; i++) {
            Item *it = &c->it[i];
            BOOL del = it->act == ACT_DELL || it->act == ACT_DELR;
            int from = it->act == ACT_LR || it->act == ACT_DELL ? 0 : 1;
            if (it->act == ACT_NONE || del != pass)
                continue;
            if (!(src[k] = AllocVec(ZPATH_MAX, MEMF_ANY)))
                goto fail;
            full_path(c, from, it->rel, src[k], ZPATH_MAX);
            if (!del) {
                char up[ZPATH_MAX], *s;
                if (!(dst[k] = AllocVec(ZPATH_MAX, MEMF_ANY)))
                    goto fail;
                xstrlcpy(up, it->rel, sizeof(up));
                if ((s = strrchr(up, '/')))
                    *s = 0;
                else
                    up[0] = 0;
                full_path(c, from ^ 1, up, dst[k], ZPATH_MAX);
            }
            k++;
        }
    if (src && dst)
        return fileops_sync(src, dst, k);
fail:
    if (src) fileops_free_paths(src, n);
    if (dst) fileops_free_paths(dst, n);
    gui_message("Zorro - Compare Folders", "Not enough memory.");
    return FALSE;
}

/* the panes' folders; FALSE: not two folders */
static BOOL cmp_init(Cmp *c)
{
    int i;
    ULONG l;
    memset(c, 0, sizeof(*c));
    NewList((struct List *)&c->todo);
    if (zsplit == SPLIT_NONE || !zpane[0].path[0] || !zpane[1].path[0]) {
        gui_message("Zorro - Compare Folders", "Split the view (F3) and open one folder on each side.");
        return FALSE;
    }
    for (i = 0; i < 2; i++) {
        if (zpane[i].virt || zpane[i].arc) {
            gui_message("Zorro - Compare Folders", "Both sides must show a folder on a drive or a server.");
            return FALSE;
        }
        xstrlcpy(c->root[i], zpane[i].path, sizeof(c->root[i]));
        c->rem[i] = zpane[i].rem;
    }
    if (c->rem[0] && c->rem[1]) {
        gui_message("Zorro - Compare Folders", "One of the two folders must be on this computer.");
        return FALSE;
    }
    /* (512: ZPATH_MAX of the paths, less the "/" and the end) */
    l = strlen(c->root[0]) > strlen(c->root[1]) ? strlen(c->root[0]) : strlen(c->root[1]);
    c->relmax = l + 2 < ZPATH_MAX ? ZPATH_MAX - 2 - l : 0;
    for (i = 0; i < 2; i++) {
        /* one inside the other would copy into itself for ever */
        l = strlen(c->root[i]);
        if (!Strnicmp((STRPTR)c->root[i ^ 1], (STRPTR)c->root[i], l)) {
            char e = c->root[i ^ 1][l], z = l ? c->root[i][l - 1] : 0;
            if (!e || e == '/' || z == ':' || z == '/') {
                gui_message("Zorro - Compare Folders", e ? "One of the folders is inside the other."
                                                         : "Both sides show the same folder.");
                return FALSE;
            }
        }
    }
    return TRUE;
}

/* without a window, for ARexx: "<left> <right> <lnew> <rnew> <diff> <kind> <same> <unread>" */
BOOL compare_batch(int mode, BOOL sub, BOOL contents, BOOL run, char *result, ULONG len)
{
    Cmp *c = AllocVec(sizeof(Cmp), MEMF_ANY | MEMF_CLEAR);
    BOOL ok = FALSE;
    result[0] = 0;
    if (!c)
        return FALSE;
    if (mode >= 0 && mode < MODE_COUNT && cmp_init(c) && cmp_start(c, sub, contents)) {
        ULONG st[ST_COUNT] = { 0 }, i;
        gui_busy(TRUE);
        while (cmp_step(c, 1000))
            ;
        gui_busy(FALSE);
        for (i = 0; i < c->n; i++)
            st[c->it[i].state]++;
        snprintf(result, len, "%lu %lu %lu %lu %lu %lu %lu %lu", (unsigned long)st[0], (unsigned long)st[1],
                 (unsigned long)st[2], (unsigned long)st[3], (unsigned long)st[4], (unsigned long)st[5],
                 (unsigned long)c->same, (unsigned long)c->unread);
        plan(c, mode);
        if (run) {
            ULONG v[5];
            tally(c, v);
            ok = v[ACT_NONE] == c->n || start(c);       /* nothing to do is fine */
        } else
            ok = TRUE;
    }
    cmp_free(c);
    FreeVec(c);
    return ok;
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

enum { G_LIST = 1, G_MODE0, G_SUB = 10, G_CONT, G_GO, G_CANCEL };

static struct ColumnInfo cols[] = {
    { 30, (STRPTR)"Name", CIF_WEIGHTED },
    { 32, NULL, CIF_WEIGHTED },
    { 6,  (STRPTR)"", CIF_WEIGHTED },
    { 32, NULL, CIF_WEIGHTED },
    { -1, (STRPTR)~0, -1 }
};

static struct Node *make_row(Item *i)
{
    return AllocListBrowserNode(4,
        LBNA_UserData, (ULONG)i,
        LBNA_Column, 0, LBNCA_Text, (ULONG)i->rel,
        LBNA_Column, 1, LBNCA_Text, (ULONG)i->txt[0],
        LBNA_Column, 2, LBNCA_Text, (ULONG)act_text(i->act), LBNCA_Justification, LCJ_CENTER,
        LBNA_Column, 3, LBNCA_Text, (ULONG)i->txt[1],
        TAG_DONE);
}

static void set_status(Cmp *c, Object *status, struct Window *w, char *stat, ULONG len)
{
    ULONG v[5];
    tally(c, v);
    if (!c->done)
        snprintf(stat, len, "Comparing...  %lu folders, %lu same, %lu different",
                 (unsigned long)c->folders, (unsigned long)c->same, (unsigned long)c->n);
    else {
        ULONG k = snprintf(stat, len, "%lu different, %lu same.  To do: %lu to the right, %lu to the left, %lu to delete",
                           (unsigned long)c->n, (unsigned long)c->same, (unsigned long)v[ACT_LR],
                           (unsigned long)v[ACT_RL], (unsigned long)(v[ACT_DELL] + v[ACT_DELR]));
        if (c->unread && k < len)
            k += snprintf(stat + k, len - k, ".  %lu not readable, left alone", (unsigned long)c->unread);
        if (c->full && k < len)
            snprintf(stat + k, len - k, ".  Too many: the rest after these");
    }
    SetGadgetAttrs((struct Gadget *)status, w, NULL, GA_Text, (ULONG)stat, TAG_DONE);
}

/* TRUE: go on. Deleting is asked about, with where and how many */
static BOOL confirm(Cmp *c, struct Window *w)
{
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"Zorro - Compare Folders",
                             (STRPTR)"%s", (STRPTR)"Synchronize|Cancel" };
    char t[2 * ZPATH_MAX + 200];
    ULONG v[5], k = 0;
    int i;
    tally(c, v);
    if (!v[ACT_DELL] && !v[ACT_DELR])
        return TRUE;
    for (i = 0; i < 2; i++) {
        ULONG d = v[i ? ACT_DELR : ACT_DELL];
        if (d)
            k += snprintf(t + k, sizeof(t) - k, "%lu item%s will be deleted in\n%s\n\n", (unsigned long)d,
                          d == 1 ? "" : "s", c->root[i]);
    }
    snprintf(t + k, sizeof(t) - k, "Deleted files do not go to the Trash.");
    return gui_easy(w, &es, NULL, (ULONG)t) == 1;
}

static Object *radio(ULONG id, const char *text, BOOL on)
{
    return CheckBoxObject,
        GA_ID, id, GA_RelVerify, TRUE, GA_Selected, on, GA_Text, (ULONG)text,
    End;
}

void compare_window(void)
{
    static const char *modes[MODE_COUNT] = {
        "Update right", "Update left", "Update both", "Make right like left", "Make left like right"
    };
    static int mode = MODE_BOTH;
    static BOOL sub = TRUE, contents = FALSE;
    static char stat[240], title[2][40];
    Cmp *c;
    struct List l;
    Object *wo, *lb, *status, *gob, *mo[MODE_COUNT], *so, *co;
    struct Window *w;
    LONG wd, ht;
    BOOL ok = FALSE, done = FALSE, usable = FALSE, small = zscr->Height < 300;
    ULONG shown = 0;
    int i;

    if (zjob || zwaiting) {
        gui_flash("Wait until the file operations have finished");
        return;
    }
    if (!(c = AllocVec(sizeof(Cmp), MEMF_ANY | MEMF_CLEAR)))
        return;
    if (!cmp_init(c)) {
        FreeVec(c);
        return;
    }
    NewList(&l);
    for (i = 0; i < 2; i++) {
        char t[32];
        tab_label(c->root[i], t, sizeof(t));
        snprintf(title[i], sizeof(title[i]), "%s: %s", i ? "Right" : "Left", t);
        cols[1 + i * 2].ci_Title = (STRPTR)title[i];
    }

    wd = zscr->Width < 800 ? zscr->Width : 760;
    ht = small ? zscr->Height - zscr->BarHeight - 1 : zscr->Height < 460 ? zscr->Height - 40 : 420;
    wo = WindowObject,
        WA_Title, (ULONG)"Zorro - Compare and Sync Folders",
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Left, gui_mid_x(wd), WA_Top, gui_mid_y(ht), WA_Width, wd, WA_Height, ht,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY | IDCMP_NEWSIZE,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, mo[MODE_RIGHT] = radio(G_MODE0 + MODE_RIGHT, modes[MODE_RIGHT], mode == MODE_RIGHT),
                LAYOUT_AddChild, mo[MODE_LEFT] = radio(G_MODE0 + MODE_LEFT, modes[MODE_LEFT], mode == MODE_LEFT),
                LAYOUT_AddChild, mo[MODE_BOTH] = radio(G_MODE0 + MODE_BOTH, modes[MODE_BOTH], mode == MODE_BOTH),
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, mo[MODE_MRIGHT] = radio(G_MODE0 + MODE_MRIGHT, modes[MODE_MRIGHT], mode == MODE_MRIGHT),
                LAYOUT_AddChild, mo[MODE_MLEFT] = radio(G_MODE0 + MODE_MLEFT, modes[MODE_MLEFT], mode == MODE_MLEFT),
                LAYOUT_AddChild, HLayoutObject, End,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, so = radio(G_SUB, "With subfolders", sub),
                LAYOUT_AddChild, co = radio(G_CONT, "Compare the contents too", contents && !c->rem[0] && !c->rem[1]),
                LAYOUT_AddChild, HLayoutObject, End,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, lb = ListBrowserObject,
                GA_ID, G_LIST, GA_RelVerify, TRUE,
                LISTBROWSER_ColumnInfo, (ULONG)cols,
                LISTBROWSER_ColumnTitles, TRUE,
                LISTBROWSER_Labels, (ULONG)&l,
                LISTBROWSER_ShowSelected, TRUE,
                LISTBROWSER_AutoWheel, TRUE,
                LISTBROWSER_Spacing, small ? 0 : 2,
            End,
            CHILD_MinHeight, zscr->Font->ta_YSize * 5,
            LAYOUT_AddChild, status = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE,
                GA_Text, (ULONG)"Click a row to change what is done with it",
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, gob = ButtonObject, GA_ID, G_GO, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Synchronize", GA_Disabled, TRUE, End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_CANCEL, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Close", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!wo) {
        FreeVec(c);
        return;
    }
    gui_busy(TRUE);
    if ((w = RA_OpenWindow(wo))) {
        BOOL again = TRUE, replan = FALSE, more = FALSE;
        ULONG sig = 0, last = 0;
        GetAttr(WINDOW_SigMask, wo, &sig);
        if (c->rem[0] || c->rem[1])
            SetGadgetAttrs((struct Gadget *)co, w, NULL, GA_Disabled, TRUE, TAG_DONE);
        while (!done) {
            ULONG m;
            UWORD code;
            if (again) {
                /* (from the start, with other settings) */
                again = FALSE;
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
                FreeListBrowserList(&l);
                NewList(&l);
                shown = 0;
                if (!(more = cmp_start(c, sub, contents))) {
                    gui_message("Zorro - Compare Folders", "Not enough memory.");
                    break;
                }
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, (ULONG)&l, TAG_DONE);
            }
            if (more) {
                more = cmp_step(c, 60);
                if (!more)
                    replan = TRUE;
                else if (zmillis() - last > 300) {
                    last = zmillis();
                    set_status(c, status, w, stat, sizeof(stat));
                }
            }
            if (replan) {
                /* the rows, when all is known (the array has moved until then) */
                ULONG top = 0;
                replan = FALSE;
                plan(c, mode);
                GetAttr(LISTBROWSER_Top, lb, &top);
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
                FreeListBrowserList(&l);
                NewList(&l);
                for (shown = 0; shown < c->n; shown++) {
                    struct Node *n = make_row(&c->it[shown]);
                    if (n)
                        AddTail(&l, n);
                }
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, (ULONG)&l,
                               LISTBROWSER_Top, top, TAG_DONE);
                set_status(c, status, w, stat, sizeof(stat));
            }
            {
                ULONG v[5];
                BOOL u;
                tally(c, v);
                u = c->done && c->n > v[ACT_NONE];
                if (u != usable) {
                    usable = u;
                    SetGadgetAttrs((struct Gadget *)gob, w, NULL, GA_Disabled, !u, TAG_DONE);
                    RefreshGList((struct Gadget *)gob, w, NULL, 1);
                }
            }
            if (!more)
                gui_wait(sig, w);
            while (!done && !again && (m = RA_HandleInput(wo, &code)) != WMHI_LASTMSG) {
                ULONG id = m & WMHI_GADGETMASK, on = 0;
                switch (m & WMHI_CLASSMASK) {
                case WMHI_CLOSEWINDOW:
                    done = TRUE;
                    break;
                case WMHI_RAWKEY:
                    if (code == 0x45) done = TRUE;              /* Esc */
                    break;
                case WMHI_GADGETUP:
                    if (id >= G_MODE0 && id < G_MODE0 + MODE_COUNT) {
                        /* one of them is on, always */
                        mode = id - G_MODE0;
                        for (i = 0; i < MODE_COUNT; i++) {
                            SetGadgetAttrs((struct Gadget *)mo[i], w, NULL, GA_Selected, i == mode, TAG_DONE);
                            RefreshGList((struct Gadget *)mo[i], w, NULL, 1);
                        }
                        replan = c->done;
                        break;
                    }
                    switch (id) {
                    case G_SUB:
                        GetAttr(GA_Selected, so, &on);
                        sub = on != 0;
                        again = TRUE;
                        break;
                    case G_CONT:
                        GetAttr(GA_Selected, co, &on);
                        contents = on != 0;
                        again = TRUE;
                        break;
                    case G_LIST: {
                        struct Node *n = NULL;
                        Item *it = NULL;
                        ULONG ev = 0;
                        GetAttr(LISTBROWSER_RelEvent, lb, &ev);
                        if (ev & (LBRE_TITLECLICK | LBRE_COLUMNADJUST))
                            break;
                        GetAttr(LISTBROWSER_SelectedNode, lb, (ULONG *)&n);
                        if (n)
                            GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&it, TAG_DONE);
                        if (it) {
                            ULONG top = 0;
                            next_act(it);
                            GetAttr(LISTBROWSER_Top, lb, &top);
                            SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
                            SetListBrowserNodeAttrs(n, LBNA_Column, 2, LBNCA_Text, (ULONG)act_text(it->act),
                                                    TAG_DONE);
                            SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, (ULONG)&l,
                                           LISTBROWSER_Top, top, TAG_DONE);
                            set_status(c, status, w, stat, sizeof(stat));
                        }
                        break;
                    }
                    case G_GO:
                        if (usable && confirm(c, w))
                            ok = done = TRUE;
                        break;
                    case G_CANCEL:
                        done = TRUE;
                        break;
                    }
                    break;
                }
            }
        }
    }
    DisposeObject(wo);
    gui_wait_done();
    FreeListBrowserList(&l);
    gui_busy(FALSE);
    if (ok)
        start(c);
    cmp_free(c);
    FreeVec(c);
}
