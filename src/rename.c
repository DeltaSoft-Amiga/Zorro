/*
 * Zorro - Rename for several files at once (F2 with more than one selected).
 *
 * A template makes the new names: * is the old name, ### a number with that
 * many digits. Find/Replace works on the result. Everything is checked
 * before the first file is touched, and if one rename fails after all, those
 * already done are undone: it is all or nothing.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <intuition/icclass.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/string.h>
#include <gadgets/integer.h>
#include <gadgets/checkbox.h>
#include <gadgets/button.h>
#include <gadgets/listbrowser.h>
#include <images/label.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <intuition/sghooks.h>
#include <devices/inputevent.h>
#include <proto/string.h>
#include <proto/integer.h>
#include <proto/checkbox.h>
#include <proto/button.h>
#include <proto/listbrowser.h>
#include <proto/label.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "utext.h"
#include <proto/graphics.h>
#include "net.h"
#include "fileops.h"
#include "strfield.h"

#define SHOWN 100                       /* names in the preview */

typedef struct {
    char  tmpl[ZNAME_MAX], find[ZNAME_MAX], repl[ZNAME_MAX];
    LONG  start;
    BOOL  keepext;
} Rule;

typedef struct {
    const char *old;
    char  *neu;
    BOOL   dir, same;                   /* same: the name does not change */
} Item;

typedef struct {
    Pane  *p;
    Item  *it;
    ULONG  n;
    char  *names;                       /* n * ZNAME_MAX for the new names */
    LONG  *hash;                        /* index + 1 into it[], 0 = free */
    ULONG  hsize;                       /* a power of two, > 2n */
} Batch;

/* ------------------------------------------------------------------ */
/* the names                                                           */

static ULONG hash_name(const char *s)
{
    ULONG h = 5381;
    while (*s)
        h = h * 33 + ToLower((UBYTE)*s++);
    return h ^ (h >> 15);
}

/* the other item with this old (by = 0) or new (by = 1) name, or -1 */
static LONG lookup(Batch *b, const char *name, int by)
{
    ULONG k = hash_name(name) & (b->hsize - 1);
    while (b->hash[k]) {
        LONG i = b->hash[k] - 1;
        if (!Stricmp((STRPTR)(by ? b->it[i].neu : b->it[i].old), (STRPTR)name))
            return i;
        k = (k + 1) & (b->hsize - 1);
    }
    return -1;
}

static void insert(Batch *b, const char *name, LONG i)
{
    ULONG k = hash_name(name) & (b->hsize - 1);
    while (b->hash[k])
        k = (k + 1) & (b->hsize - 1);
    b->hash[k] = i + 1;
}

static void clear_hash(Batch *b)
{
    memset(b->hash, 0, b->hsize * sizeof(LONG));
}

/* add to out[len]; FALSE when it is full */
static BOOL add(char *out, ULONG *o, const char *s, ULONG n)
{
    if (*o + n >= ZNAME_MAX)
        return FALSE;
    memcpy(out + *o, s, n);
    *o += n;
    out[*o] = 0;
    return TRUE;
}

/* the new name of one file; FALSE = too long */
static BOOL make_name(const Rule *r, const Item *it, LONG num, char *out)
{
    char base[ZNAME_MAX], tmp[ZNAME_MAX];
    const char *ext = "", *s, *dot;
    ULONG o = 0, fl = strlen(r->find);

    if (strlen(it->old) >= sizeof(base))
        return FALSE;                   /* a server's: never shorten it unasked */
    strcpy(base, it->old);
    dot = strrchr(it->old, '.');
    if (r->keepext && !it->dir && dot && dot > it->old) {
        ext = dot;
        base[dot - it->old] = 0;
    }
    tmp[0] = 0;
    for (s = r->tmpl; *s; ) {
        if (*s == '*') {
            if (!add(tmp, &o, base, strlen(base)))
                return FALSE;
            s++;
        } else if (*s == '#') {
            char d[24];
            LONG w = 0;
            while (s[w] == '#') w++;
            snprintf(d, sizeof(d), "%0*ld", (int)(w > 9 ? 9 : w), (long)num);
            if (!add(tmp, &o, d, strlen(d)))
                return FALSE;
            s += w;
        } else if (!add(tmp, &o, s++, 1))
            return FALSE;
    }
    o = 0;
    out[0] = 0;
    for (s = tmp; *s; ) {
        if (fl && !Strnicmp((STRPTR)s, (STRPTR)r->find, fl)) {
            if (!add(out, &o, r->repl, strlen(r->repl)))
                return FALSE;
            s += fl;
        } else if (!add(out, &o, s++, 1))
            return FALSE;
    }
    return add(out, &o, ext, strlen(ext));
}

/* all new names, and what is wrong with them ("" = fine); how many change */
static ULONG plan(Batch *b, const Rule *r, char *err, ULONG elen)
{
    ULONG i, changed = 0;
    err[0] = 0;
    for (i = 0; i < b->n; i++) {
        Item *it = &b->it[i];
        if (!make_name(r, it, r->start + i, it->neu)) {
            if (!err[0]) snprintf(err, elen, "The new name of \"%.40s\" is too long", it->old);
            xstrlcpy(it->neu, it->old, ZNAME_MAX);
        } else if (!it->neu[0]) {
            if (!err[0]) snprintf(err, elen, "\"%.40s\" would have no name", it->old);
        } else if (strpbrk(it->neu, "/:")) {
            if (!err[0]) xstrlcpy(err, "A name cannot contain \"/\" or \":\"", elen);
        }
        it->same = !strcmp(it->neu, it->old);
        changed += !it->same;
    }
    if (err[0])
        return changed;
    clear_hash(b);
    for (i = 0; i < b->n; i++) {
        if (lookup(b, b->it[i].neu, 1) >= 0) {
            snprintf(err, elen, "Two files would be called \"%.40s\"", b->it[i].neu);
            return changed;
        }
        insert(b, b->it[i].neu, i);
    }
    /* the files that stay: is one in the way? (new names are in the table) */
    {
        ZListing *l = &b->p->lst;
        LONG *neu = b->hash, *old = AllocVec(b->hsize * sizeof(LONG), MEMF_ANY | MEMF_CLEAR);
        if (!old) {
            xstrlcpy(err, "Not enough memory", elen);
            return changed;
        }
        b->hash = old;
        for (i = 0; i < b->n; i++)
            insert(b, b->it[i].old, i);
        for (i = 0; i < l->count && !err[0]; i++) {
            b->hash = neu;
            if (lookup(b, l->ent[i]->name, 1) >= 0) {
                b->hash = old;
                if (lookup(b, l->ent[i]->name, 0) < 0)
                    snprintf(err, elen, "\"%.40s\" exists already", l->ent[i]->name);
            }
        }
        b->hash = neu;
        FreeVec(old);
    }
    return changed;
}

/* ------------------------------------------------------------------ */
/* the files                                                           */

/* from and to are names in the pane's folder. 1 done, 0 failed */
static BOOL do_one(Pane *p, const char *from, const char *to, char *err, ULONG elen)
{
    static char a[ZPATH_MAX], b[ZPATH_MAX];
    if (p->rem) {
        pane_remote_path(p, from, a, sizeof(a));
        pane_remote_path(p, to, b, sizeof(b));
        if (rem_rename(p->rem, a, b))
            return TRUE;
        if (err) xstrlcpy(err, p->rem->error, elen);
        return FALSE;
    }
    if (!path_join(a, sizeof(a), p->path, from) || !path_join(b, sizeof(b), p->path, to))
        SetIoErr(ERROR_OBJECT_TOO_LARGE);
    else if (Rename((STRPTR)a, (STRPTR)b)) {
        undo_add(a, b);
        return TRUE;
    }
    if (err) Fault(IoErr(), NULL, (STRPTR)err, elen);
    return FALSE;
}

static BOOL exists(Pane *p, const char *name)
{
    static char a[ZPATH_MAX];
    BPTR l;
    path_join(a, sizeof(a), p->path, name);
    if (!(l = Lock((STRPTR)a, SHARED_LOCK)))
        return FALSE;
    UnLock(l);
    return TRUE;
}

/* one step of the batch: file and its icon. The icon is not worth stopping
 * for, but the file is */
static BOOL step(Pane *p, const char *from, const char *to, char *err, ULONG elen)
{
    char fi[ZNAME_MAX + 8], ti[ZNAME_MAX + 8];
    if (!do_one(p, from, to, err, elen))
        return FALSE;
    if (!p->rem && !str_endsi(from, ".info")) {
        snprintf(fi, sizeof(fi), "%s.info", from);
        snprintf(ti, sizeof(ti), "%s.info", to);
        if (exists(p, fi))
            do_one(p, fi, ti, NULL, 0);
    }
    return TRUE;
}

static void temp_name(ULONG i, char *out, ULONG len)
{
    snprintf(out, len, "zorro-rename.%05lu", (unsigned long)i);
}

/* TRUE: every name is changed. FALSE: none is (or err says so) */
static BOOL run(Batch *b, char *err, ULONG elen)
{
    ULONG i, k;
    BOOL two = FALSE, ok = TRUE, bad = FALSE;
    char t[32], why[128] = "", which[ZNAME_MAX] = "";

    /* a new name that another file in the batch still has (1->2, 2->3):
     * all go through temporary names */
    undo_begin();
    clear_hash(b);
    for (i = 0; i < b->n; i++)
        insert(b, b->it[i].old, i);
    for (i = 0; i < b->n && !two; i++) {
        LONG o = lookup(b, b->it[i].neu, 0);
        two = o >= 0 && o != (LONG)i;
    }
    for (i = 0; i < b->n && ok; i++) {
        Item *it = &b->it[i];
        if (it->same)
            continue;
        temp_name(i, t, sizeof(t));
        if (!(ok = step(b->p, it->old, two ? t : it->neu, why, sizeof(why)))) {
            xstrlcpy(which, it->old, sizeof(which));
            break;
        }
    }
    if (!ok) {
        for (k = i; k-- > 0; )
            if (!b->it[k].same) {
                temp_name(k, t, sizeof(t));
                bad |= !step(b->p, two ? t : b->it[k].neu, b->it[k].old, NULL, 0);
            }
    } else if (two) {
        for (i = 0; i < b->n; i++) {
            if (b->it[i].same)
                continue;
            temp_name(i, t, sizeof(t));
            if (!(ok = step(b->p, t, b->it[i].neu, why, sizeof(why)))) {
                xstrlcpy(which, b->it[i].old, sizeof(which));
                break;
            }
        }
        if (!ok) {
            /* the done ones out of the way first, then all back */
            for (k = 0; k < i; k++)
                if (!b->it[k].same) {
                    temp_name(k, t, sizeof(t));
                    bad |= !step(b->p, b->it[k].neu, t, NULL, 0);
                }
            for (k = 0; k < b->n; k++)
                if (!b->it[k].same) {
                    temp_name(k, t, sizeof(t));
                    bad |= !step(b->p, t, b->it[k].old, NULL, 0);
                }
        }
    }
    if (!ok)
        snprintf(err, elen, "Cannot rename \"%.60s\":\n%s\n\n%s", which, why,
                 bad ? "Some files could not get their old name back."
                     : "All files have their old names.");
    for (i = k = 0; i < b->n; i++)
        k += !b->it[i].same;
    undo_end(ok, k);
    return ok;
}

/* ------------------------------------------------------------------ */

static void batch_free(Batch *b)
{
    if (b->it) FreeVec(b->it);
    if (b->names) FreeVec(b->names);
    if (b->hash) FreeVec(b->hash);
    memset(b, 0, sizeof(*b));
}

static BOOL batch_init(Batch *b, Pane *p)
{
    ULONG n = pane_selected_count(p), i, k;
    ZEntry **v;
    memset(b, 0, sizeof(*b));
    b->p = p;
    if (!n || !(v = AllocVec(n * sizeof(*v), MEMF_ANY)))
        return FALSE;
    n = pane_selected_entries(p, v, n);
    for (b->hsize = 64; b->hsize < n * 2 + 2; b->hsize *= 2)
        ;
    b->it = AllocVec(n * sizeof(Item), MEMF_ANY | MEMF_CLEAR);
    b->names = AllocVec(n * ZNAME_MAX, MEMF_ANY | MEMF_CLEAR);
    b->hash = AllocVec(b->hsize * sizeof(LONG), MEMF_ANY | MEMF_CLEAR);
    if (!b->it || !b->names || !b->hash) {
        FreeVec(v);
        batch_free(b);
        return FALSE;
    }
    for (i = 0; i < n; i++) {
        b->it[i].old = (char *)v[i]->name;
        b->it[i].dir = v[i]->dtype > 0;
        insert(b, b->it[i].old, i);
    }
    b->n = n;
    /* an icon whose file is selected too goes with its file */
    if (!p->rem) {
        for (i = k = 0; i < n; i++) {
            char f[ZNAME_MAX];
            ULONG l = strlen(b->it[i].old);
            if (l > 5 && str_endsi(b->it[i].old, ".info")) {
                xstrlcpy(f, b->it[i].old, l - 4 < sizeof(f) ? l - 4 : sizeof(f));
                if (lookup(b, f, 0) >= 0) {
                    v[i] = NULL;
                    continue;
                }
            }
        }
        for (i = 0; i < n; i++)
            if (v[i])
                b->it[k++] = b->it[i];
        b->n = k;
    }
    for (i = 0; i < b->n; i++)
        b->it[i].neu = b->names + i * ZNAME_MAX;
    FreeVec(v);
    return b->n > 0;
}

static BOOL finish(Batch *b)
{
    char err[400], first[ZNAME_MAX];
    Pane *p = b->p;
    ULONG n = 0, i;
    BOOL ok;
    gui_busy(TRUE);
    ok = run(b, err, sizeof(err));
    gui_busy(FALSE);
    for (i = 0; i < b->n; i++)
        n += !b->it[i].same;
    xstrlcpy(first, b->it[0].neu, sizeof(first));
    batch_free(b);                      /* its names are the listing's */
    pane_refresh(p, TRUE);
    if (!ok) {
        gui_message("Zorro - Rename", err);
        return FALSE;
    }
    pane_typeahead(p, first);
    snprintf(err, sizeof(err), "%lu item%s renamed", (unsigned long)n, n == 1 ? "" : "s");
    gui_flash(err);
    return TRUE;
}

/* without a window, for ARexx */
BOOL rename_batch(Pane *p, const char *tmpl, const char *find, const char *repl, LONG start)
{
    Batch b;
    Rule r;
    char err[128];
    if (p->virt || p->arc || !batch_init(&b, p))
        return FALSE;
    xstrlcpy(r.tmpl, tmpl, sizeof(r.tmpl));
    xstrlcpy(r.find, find ? find : "", sizeof(r.find));
    xstrlcpy(r.repl, repl ? repl : "", sizeof(r.repl));
    r.start = start;
    r.keepext = TRUE;
    if (!plan(&b, &r, err, sizeof(err)) || err[0]) {
        batch_free(&b);
        gui_message("Zorro - Rename", err[0] ? err : "No name would change.");
        return FALSE;
    }
    return finish(&b);
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

enum { G_TMPL = 1, G_FIND, G_REPL, G_START, G_EXT, G_OK, G_CANCEL };

static struct ColumnInfo cols[] = {
    { 50, (STRPTR)"Now", CIF_WEIGHTED },
    { 50, (STRPTR)"New name", CIF_WEIGHTED },
    { -1, (STRPTR)~0, -1 }
};

static BOOL rename_wide;                /* some of the names are in UTF-8 */

static void get_str(Object *o, char *out, ULONG len)
{
    STRPTR s = NULL;
    GetAttr(STRINGA_TextVal, o, (ULONG *)&s);
    xstrlcpy(out, s ? (char *)s : "", len);
    ut_typed(out, len, rename_wide);
}

/* TRUE if the rule in the gadgets is another one than r */
static BOOL read_rule(Object *t, Object *f, Object *rp, Object *st, Object *ex, Rule *r)
{
    static Rule now;
    ULONG v = 0;
    memset(&now, 0, sizeof(now));
    get_str(t, now.tmpl, sizeof(now.tmpl));
    get_str(f, now.find, sizeof(now.find));
    get_str(rp, now.repl, sizeof(now.repl));
    GetAttr(INTEGER_Number, st, &v);
    now.start = v;
    GetAttr(GA_Selected, ex, &v);
    now.keepext = v != 0;
    if (!strcmp(now.tmpl, r->tmpl) && !strcmp(now.find, r->find) && !strcmp(now.repl, r->repl) &&
        now.start == r->start && now.keepext == r->keepext)
        return FALSE;
    *r = now;
    return TRUE;
}

/* a name that the system's font cannot write (the column is in the hook) */
static ULONG cell_render(struct Hook *h, struct Node *node, struct LBDrawMsg *msg)
{
    struct RastPort *rp = msg->lbdm_RastPort;
    struct Rectangle *r = &msg->lbdm_Bounds;
    Item *it = NULL;
    const char *s;
    if (msg->lbdm_MethodID != LB_DRAW)
        return LBCB_UNKNOWN;
    GetListBrowserNodeAttrs(node, LBNA_UserData, (ULONG)&it, TAG_DONE);
    if (!it)
        return LBCB_OK;
    s = h->h_Data ? it->neu : it->old;
    SetAPen(rp, zdri ? zdri->dri_Pens[TEXTPEN] : 1);
    SetDrMd(rp, JAM1);
    Move(rp, r->MinX, r->MinY + (r->MaxY - r->MinY + 1 - rp->TxHeight) / 2 + rp->TxBaseline);
    ut_text(rp, s, ut_fit(rp, s, strlen(s), r->MaxX - r->MinX + 1));
    return LBCB_OK;
}
static struct Hook cellhook[2] = {
    { { NULL, NULL }, (ULONG (*)())HookEntry, (ULONG (*)())cell_render, (APTR)0 },
    { { NULL, NULL }, (ULONG (*)())HookEntry, (ULONG (*)())cell_render, (APTR)1 } };

static void set_cell(struct Node *n, ULONG col, const char *s)
{
    struct TextFont *tf = zdri && zdri->dri_Font ? zdri->dri_Font : zscr->RastPort.Font;
    if (s && ut_wide(s, strlen(s))) {
        ut_prepare(tf, s, strlen(s));
        SetListBrowserNodeAttrs(n, LBNA_Column, col,
                                LBNCA_RenderHook, (ULONG)&cellhook[col], LBNCA_HookHeight, UT_LINE(tf->tf_YSize), TAG_DONE);
    } else
        SetListBrowserNodeAttrs(n, LBNA_Column, col, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)s, TAG_DONE);
}

static void fill(Batch *b, struct List *l)
{
    ULONG i;
    struct Node *n;
    FreeListBrowserList(l);
    NewList(l);
    for (i = 0; i < b->n && i < SHOWN; i++)
        if ((n = AllocListBrowserNode(2, LBNA_UserData, (ULONG)&b->it[i], TAG_DONE))) {
            set_cell(n, 0, b->it[i].old);
            set_cell(n, 1, b->it[i].neu);
            AddTail(l, n);
        }
}

/* Tab goes to the next field. GA_TabCycle hangs the whole machine here
 * (V47 string.gadget in nested layouts), so an edit hook ends the gadget
 * instead and leaves a mark (the code does not come through), and the
 * window's loop activates the next one. It runs in input.device: nothing but this may be done in it. */
static volatile LONG tabbed;            /* the field Tab was pressed in */
static volatile BOOL escaped;           /* Esc in a field, which would keep it */

static ULONG tab_hook(register struct Hook *h __asm("a0"), register struct SGWork *sgw __asm("a2"),
                      register ULONG *cmd __asm("a1"))
{
    if (*cmd != SGH_KEY)
        return 0;
    if (sgw->IEvent && sgw->IEvent->ie_Code == 0x42) {
        sgw->Actions &= ~SGA_USE;
        sgw->Actions |= SGA_END;
        tabbed = (LONG)h->h_Data;
    } else if (sgw->IEvent && sgw->IEvent->ie_Code == 0x45) {
        sgw->Actions &= ~(SGA_USE | SGA_BEEP);
        escaped = TRUE;
    }
    return ~0UL;
}

static struct Hook tabhook[3] = {
    { { NULL, NULL }, (ULONG (*)())tab_hook, NULL, (APTR)G_TMPL },
    { { NULL, NULL }, (ULONG (*)())tab_hook, NULL, (APTR)G_FIND },
    { { NULL, NULL }, (ULONG (*)())tab_hook, NULL, (APTR)G_REPL },
};

BOOL rename_window(Pane *p)
{
    int i;
    static char title[48], stat[160], err[128];
    static Rule r;
    Batch b;
    struct List l;
    Object *wo, *root, *t, *f, *rp, *st, *ex, *lb, *status, *okb;
    struct Window *w;
    LONG wd, ht;
    BOOL ok = FALSE, done = FALSE, usable = FALSE;
    ULONG changed = 0;

    if (!batch_init(&b, p))
        return FALSE;
    rename_wide = FALSE;
    for (i = 0; i < (int)b.n; i++)
        if (ut_wide(b.it[i].old, strlen(b.it[i].old)))
            rename_wide = TRUE;
    NewList(&l);
    snprintf(title, sizeof(title), "Zorro - Rename %lu Items", (unsigned long)b.n);
    memset(&r, 0, sizeof(r));
    r.start = -999999;                  /* so the first look is a change */

    wd = zscr->Width < 700 ? zscr->Width : 560;
    ht = zscr->Height < 300 ? zscr->Height - zscr->BarHeight - 1 : 330;
    wo = WindowObject,
        WA_Title, (ULONG)title,
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Left, gui_mid_x(wd), WA_Top, gui_mid_y(ht), WA_Width, wd, WA_Height, ht,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY | IDCMP_NEWSIZE,
        WINDOW_ParentGroup, root = VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, t = StringObject,
                GA_ID, G_TMPL, GA_RelVerify, TRUE,
                STRINGA_TextVal, (ULONG)"*", STRINGA_MaxChars, ZNAME_MAX - 1, STRINGA_EditHook, (ULONG)&tabhook[0],
            End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"New name:", End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, f = StringObject,
                    GA_ID, G_FIND, GA_RelVerify, TRUE,
                    STRINGA_TextVal, (ULONG)"", STRINGA_MaxChars, ZNAME_MAX - 1, STRINGA_EditHook, (ULONG)&tabhook[1],
                End,
                CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Find:", End,
                LAYOUT_AddChild, rp = StringObject,
                    GA_ID, G_REPL, GA_RelVerify, TRUE,
                    STRINGA_TextVal, (ULONG)"", STRINGA_MaxChars, ZNAME_MAX - 1, STRINGA_EditHook, (ULONG)&tabhook[2],
                End,
                CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Replace with:", End,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, st = IntegerObject,
                    GA_ID, G_START, GA_RelVerify, TRUE,
                    INTEGER_Number, 1, INTEGER_Minimum, 0, INTEGER_Maximum, 99999999,
                    INTEGER_MaxChars, 8, INTEGER_Arrows, TRUE,
                End,
                CHILD_Label, LabelObject, LABEL_Text, (ULONG)"First number:", End,
                CHILD_WeightedWidth, 40,
                LAYOUT_AddChild, ex = CheckBoxObject,
                    GA_ID, G_EXT, GA_RelVerify, TRUE, GA_Selected, TRUE,
                    GA_Text, (ULONG)"Keep the extension",
                End,
                CHILD_WeightedWidth, 60,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE,
                GA_Text, (ULONG)"* = the old name   # = a number, ### = 001",
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, lb = ListBrowserObject,
                GA_ReadOnly, TRUE,
                LISTBROWSER_ColumnInfo, (ULONG)cols,
                LISTBROWSER_ColumnTitles, TRUE,
                LISTBROWSER_Labels, (ULONG)&l,
                LISTBROWSER_ShowSelected, FALSE,
            End,
            CHILD_MinHeight, zscr->Font->ta_YSize * 5,
            LAYOUT_AddChild, status = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE,
                GA_Text, (ULONG)"",
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, okb = ButtonObject, GA_ID, G_OK, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Rename", GA_Disabled, TRUE, End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_CANCEL, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Cancel", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!wo) {
        batch_free(&b);
        return FALSE;
    }
    gui_busy(TRUE);
    if ((w = RA_OpenWindow(wo))) {
        tabbed = 0;
        escaped = FALSE;
        ActivateGadget((struct Gadget *)t, w, NULL);
        while (!done) {
            ULONG m;
            UWORD code;
            BOOL enter = FALSE;
            while (!done && (m = RA_HandleInput(wo, &code)) != WMHI_LASTMSG) {
                switch (m & WMHI_CLASSMASK) {
                case WMHI_CLOSEWINDOW:
                    done = TRUE;
                    break;
                case WMHI_RAWKEY:
                    if (code == 0x45) done = TRUE;              /* Esc */
                    break;
                case WMHI_GADGETUP:
                    switch (m & WMHI_GADGETMASK) {
                    case G_TMPL: case G_FIND: case G_REPL:
                        if (!tabbed)
                            enter = TRUE;   /* Return; a click elsewhere sends nothing */
                        break;
                    case G_OK:     enter = TRUE; break;
                    case G_CANCEL: done = TRUE; break;
                    }
                    break;
                }
            }
            if (done || escaped)
                break;
            if (tabbed) {
                Object *next = tabbed == G_TMPL ? f : tabbed == G_FIND ? rp : t;
                tabbed = 0;
                if (!ActivateLayoutGadget((struct Gadget *)root, w, NULL, (ULONG)next))
                    ActivateGadget((struct Gadget *)next, w, NULL);
            }
            /* the preview follows the typing */
            if (read_rule(t, f, rp, st, ex, &r)) {
                changed = plan(&b, &r, err, sizeof(err));
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
                fill(&b, &l);
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, (ULONG)&l, TAG_DONE);
                if (err[0])
                    xstrlcpy(stat, err, sizeof(stat));
                else if (b.n > SHOWN)
                    snprintf(stat, sizeof(stat), "%lu of %lu names change (the first %ld are shown)",
                             (unsigned long)changed, (unsigned long)b.n, (long)SHOWN);
                else
                    snprintf(stat, sizeof(stat), "%lu of %lu names change",
                             (unsigned long)changed, (unsigned long)b.n);
                SetGadgetAttrs((struct Gadget *)status, w, NULL, GA_Text, (ULONG)stat, TAG_DONE);
                if (usable != (changed && !err[0])) {
                    usable = !usable;
                    SetGadgetAttrs((struct Gadget *)okb, w, NULL, GA_Disabled, !usable, TAG_DONE);
                    RefreshGList((struct Gadget *)okb, w, NULL, 1);
                }
            }
            if (enter && usable)
                ok = done = TRUE;
            else
                Delay(5), gui_raise(w);
        }
    }
    DisposeObject(wo);
    gui_wait_done();
    FreeListBrowserList(&l);
    gui_busy(FALSE);
    if (ok)
        return finish(&b);
    batch_free(&b);
    return FALSE;
}
