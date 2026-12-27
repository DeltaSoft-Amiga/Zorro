/*
 * Zorro - a pane: one location shown in a listbrowser.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/notify.h>
#include <workbench/workbench.h>
#include <gadgets/listbrowser.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/listbrowser.h>
#include <proto/wb.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "utext.h"
#include "archive.h"
#include "net.h"

#define NCOLS 5

/* ------------------------------------------------------------------ */

void pane_init(Pane *p, int id)
{
    memset(p, 0, sizeof(*p));
    p->id = id;
    NewList(&p->lbnodes);
    listing_init(&p->lst);
    p->view = VIEW_LIST;
    p->sortby = SORT_NAME;
    tabs_init(p);
}

static void free_nodes(Pane *p)
{
    struct Node *n;
    grid_empty(p);
    while ((n = RemHead(&p->lbnodes)))
        FreeListBrowserNode(n);
}

void pane_detach(Pane *p)
{
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, ~0UL, TAG_DONE);
}

void pane_attach(Pane *p)
{
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, (ULONG)&p->lbnodes, TAG_DONE);
}

void pane_free(Pane *p)
{
    int i;
    tabs_free(p);
    search_free(p);
    pane_notify_stop(p);
    pane_detach(p);
    free_nodes(p);
    if (p->gst.nodes)
        FreeVec(p->gst.nodes);
    memset(&p->gst, 0, sizeof(p->gst));
    listing_free(&p->lst);
    if (p->arc) {
        arc_close(p->arc);
        p->arc = NULL;
    }
    if (p->rem) {
        rem_close(p->rem);
        p->rem = NULL;
    }
    for (i = 0; i < p->hcount; i++)
        FreeVec(p->hist[i]);
    p->hcount = p->hpos = 0;
}

static struct Node *make_node(ZEntry *e)
{
    /* a name of another alphabet is drawn by us (utext.c), its letters made now */
    BOOL wide = e->name && ut_wide(e->name, strlen(e->name));
    if (wide)
        ut_prepare(zdri && zdri->dri_Font ? zdri->dri_Font : zscr->RastPort.Font, e->name, strlen(e->name));
    return AllocListBrowserNode(NCOLS,
            LBNA_UserData, (ULONG)e,
            LBNA_Column, 0,
                LBNCA_RenderHook, (ULONG)icon_hook(),
                LBNCA_HookHeight, ZICONH,
            LBNA_Column, 1,
                wide ? LBNCA_RenderHook : LBNCA_Text, wide ? (ULONG)name_hook() : (ULONG)e->name,
                wide ? LBNCA_HookHeight : TAG_IGNORE, UT_LINE(zdri && zdri->dri_Font ? zdri->dri_Font->tf_YSize : 8),
            LBNA_Column, 2,
                LBNCA_Text, (ULONG)e->sizetxt,
                LBNCA_Justification, LCJ_RIGHT,
            LBNA_Column, 3,
                LBNCA_Text, (ULONG)kind_name(e->kind),
            LBNA_Column, 4,
                LBNCA_Text, (ULONG)e->datetxt,
            TAG_DONE);
}

/* shown: not an icon file (unless they are wanted), and through the filter */
static BOOL entry_shown(Pane *p, ZEntry *e)
{
    if (e->kind == KIND_INFO && !p->showinfo && !(e->flags & ZEF_LONEICON))
        return FALSE;
    return filter_match(p, e->name);
}

/* (re)create the listbrowser nodes from the sorted listing */
static void build_nodes(Pane *p)
{
    ULONG i;

    free_nodes(p);
    for (i = 0; i < p->lst.count; i++) {
        ZEntry *e = p->lst.ent[i];
        struct Node *n;
        e->lbnode = NULL;
        if (!entry_shown(p, e))
            continue;
        if (!(n = make_node(e)))
            break;
        AddTail(&p->lbnodes, n);
        e->lbnode = n;
    }
}

/* entries from..count were added to the listing (a search going on) */
void pane_add_nodes(Pane *p, ULONG from)
{
    ULONG i, top = 0;
    if (p->lb)
        GetAttr(LISTBROWSER_Top, p->lb, &top);
    pane_detach(p);
    for (i = from; i < p->lst.count; i++) {
        ZEntry *e = p->lst.ent[i];
        struct Node *n;
        /* a sort in between may have made its node already */
        if (e->lbnode || !entry_shown(p, e) || !(n = make_node(e)))
            continue;
        AddTail(&p->lbnodes, n);
        e->lbnode = n;
    }
    grid_reload(p, FALSE);
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                       LISTBROWSER_Top, top,
                       TAG_DONE);
}

/* show only the names that match f ("" = all) */
void pane_set_filter(Pane *p, const char *f)
{
    if (!strcmp(f, p->filter))
        return;
    xstrlcpy(p->filter, f, sizeof(p->filter));
    filter_compile(p);
    if (p->fstr && p->ctx->win) {
        STRPTR t = NULL;
        GetAttr(STRINGA_TextVal, p->fstr, (ULONG *)&t);
        if (!t || strcmp(t, p->filter))     /* set from ARexx or Esc */
            SetGadgetAttrs((struct Gadget *)p->fstr, p->ctx->win, NULL,
                           STRINGA_TextVal, (ULONG)p->filter, TAG_DONE);
    }
    pane_detach(p);
    build_nodes(p);
    p->cursor = p->anchor = -1;
    grid_reload(p, TRUE);
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                       LISTBROWSER_Top, 0,
                       LISTBROWSER_Selected, -1,
                       TAG_DONE);
    gui_update_status();
}

static struct Node *node_at(Pane *p, LONG idx)
{
    struct Node *n;
    LONG i = 0;
    if (idx < 0)
        return NULL;
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i++)
        if (i == idx)
            return n;
    return NULL;
}

static LONG node_count(Pane *p)
{
    struct Node *n;
    LONG i = 0;
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ)
        i++;
    return i;
}

static BOOL node_selected(struct Node *n)
{
    ULONG s = 0;
    GetListBrowserNodeAttrs(n, LBNA_Selected, (ULONG)&s, TAG_DONE);
    return s != 0;
}

static ZEntry *node_entry(struct Node *n)
{
    ZEntry *e = NULL;
    if (n)
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, TAG_DONE);
    return e;
}

/* the keyboard cursor; follows the last clicked row */
ZEntry *pane_cursor(Pane *p)
{
    return node_entry(node_at(p, p->cursor));
}

/* is row idx selected? */
BOOL pane_row_selected(Pane *p, LONG idx)
{
    struct Node *n = node_at(p, idx);
    return n && node_selected(n);
}

ULONG pane_selected_count(Pane *p)
{
    struct Node *n;
    ULONG c = 0;
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ)
        if (node_selected(n))
            c++;
    return c;
}

/* the selected entries, in list order */
ULONG pane_selected_entries(Pane *p, ZEntry **v, ULONG max)
{
    struct Node *n;
    ULONG c = 0;
    for (n = p->lbnodes.lh_Head; n->ln_Succ && c < max; n = n->ln_Succ)
        if (node_selected(n) && (v[c] = node_entry(n)))
            c++;
    return c;
}

/* called after a mouse click in the listbrowser */
void pane_clicked(Pane *p, BOOL shift)
{
    LONG sel = -1;
    GetAttr(LISTBROWSER_Selected, p->lb, (ULONG *)&sel);
    if (sel >= 0) {
        p->cursor = sel;
        if (!shift)
            p->anchor = sel;
    }
}

/* ------------------------------------------------------------------ */
/* selection helpers                                                   */

/* re-show the list with the top row chosen so that 'idx' is visible */
static void show_row(Pane *p, LONG idx)
{
    LONG top = 0, vis = 0, total = node_count(p);

    if (p->grid) {
        grid_show(p, idx);
        return;
    }
    if (!p->lb)
        return;
    GetAttr(LISTBROWSER_Top, p->lb, (ULONG *)&top);
    GetAttr(LISTBROWSER_VPropVisible, p->lb, (ULONG *)&vis);
    if (vis <= 0)
        vis = 1;
    if (idx >= 0) {
        if (idx < top)
            top = idx;
        else if (idx >= top + vis)
            top = idx - vis + 1;
    }
    if (top > total - vis) top = total - vis;
    if (top < 0) top = 0;
    SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                   LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                   LISTBROWSER_Top, top,
                   TAG_DONE);
}

void pane_select_all(Pane *p, BOOL on)
{
    struct Node *n;
    pane_detach(p);
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ)
        SetListBrowserNodeAttrs(n, LBNA_Selected, on, TAG_DONE);
    show_row(p, -1);
}

/* select rows [a..b] (any order) and nothing else; the cursor goes to 'cur' */
static void select_range(Pane *p, LONG a, LONG b, LONG cur)
{
    struct Node *n;
    LONG i = 0;
    if (a > b) { LONG t = a; a = b; b = t; }
    pane_detach(p);
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i++)
        SetListBrowserNodeAttrs(n, LBNA_Selected, i >= a && i <= b, TAG_DONE);
    p->cursor = cur;
    show_row(p, cur);
}

void pane_select_only(Pane *p, LONG idx)
{
    if (idx < 0 || idx >= node_count(p))
        return;
    p->anchor = idx;
    select_range(p, idx, idx, idx);
}

static void select_name(Pane *p, const char *name)
{
    struct Node *n;
    LONG i = 0;
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i++) {
        ZEntry *e = node_entry(n);
        if (e && !Stricmp(e->name, name)) {
            pane_select_only(p, i);
            return;
        }
    }
}

void pane_move_cursor(Pane *p, LONG delta, BOOL extend)
{
    LONG idx, cnt = node_count(p);

    if (!cnt || (!p->lb && !p->grid))
        return;
    idx = p->cursor;
    if (idx < 0 || idx >= cnt)
        idx = delta > 0 ? -1 : cnt;
    idx += delta;
    if (idx < 0) idx = 0;
    if (idx >= cnt) idx = cnt - 1;

    if (extend) {
        if (p->anchor < 0 || p->anchor >= cnt)
            p->anchor = p->cursor >= 0 && p->cursor < cnt ? p->cursor : idx;
        select_range(p, p->anchor, idx, idx);
    } else
        pane_select_only(p, idx);
}

/* a click in the icon view (recorded by the gadget) */
void pane_grid_click(Pane *p)
{
    UWORD qual;
    BOOL dbl;
    LONG idx = grid_last_click(p, &qual, &dbl);
    if (grid_dragging(p)) {
        /* dragging an icon that was not selected takes it alone */
        if (idx >= 0 && idx < node_count(p) && !node_selected(node_at(p, idx))) {
            if (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT | IEQUALIFIER_CONTROL)) {
                SetListBrowserNodeAttrs(node_at(p, idx), LBNA_Selected, TRUE, TAG_DONE);
                p->cursor = idx;
                grid_redraw(p);
            } else
                pane_select_only(p, idx);
        }
        return;
    }
    if (idx < 0 || idx >= node_count(p)) {
        if (!(qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)))
            pane_select_all(p, FALSE);
        return;
    }
    if (dbl) {
        pane_select_only(p, idx);
        pane_open_selected(p);
    } else if (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) {
        if (p->anchor < 0)
            p->anchor = p->cursor >= 0 ? p->cursor : idx;
        select_range(p, p->anchor, idx, idx);
    } else if (qual & (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)) {
        struct Node *n = node_at(p, idx);
        SetListBrowserNodeAttrs(n, LBNA_Selected, !node_selected(n), TAG_DONE);
        p->cursor = p->anchor = idx;
        grid_redraw(p);
    } else
        pane_select_only(p, idx);
}

/* jump to the first entry whose name starts with prefix */
void pane_typeahead(Pane *p, const char *prefix)
{
    struct Node *n;
    LONG i = 0, len = strlen(prefix);
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i++) {
        ZEntry *e = node_entry(n);
        if (e && !Strnicmp(e->name, prefix, len)) {
            pane_select_only(p, i);
            return;
        }
    }
}

/* ------------------------------------------------------------------ */
/* volume info for the status bar                                      */

static void read_volume(Pane *p)
{
    static struct InfoData id __attribute__((aligned(4)));
    BPTR lock;

    p->voltxt[0] = 0;
    if (p->rem) {
        snprintf(p->voltxt, sizeof(p->voltxt), "%s %s", rem_proto_name(p->rem), p->rem->url.host);
        return;
    }
    if (p->virt) {
        snprintf(p->voltxt, sizeof(p->voltxt), "%s",
                 p->virt == VIRT_DEVICES ? "Drives and volumes" : "Desktop");
        return;
    }
    lock = Lock(p->path, SHARED_LOCK);
    if (p->arc) {
        if (lock) UnLock(lock);
        snprintf(p->voltxt, sizeof(p->voltxt), "%s archive, read-only",
                 p->arc->type[0] ? p->arc->type : "xad");
        return;
    }
    if (!lock)
        return;
    if (Info(lock, &id) && id.id_NumBlocks) {
        ULONG bpb = id.id_BytesPerBlock;
        ULONG freeb = id.id_NumBlocks - id.id_NumBlocksUsed;
        char f[24], t[24];
        /* in KB to stay inside 32 bits, then format */
        ULONG fk = (freeb / 4) * (bpb / 256), tk = (id.id_NumBlocks / 4) * (bpb / 256);
        if (fk < 0x400000UL) fmt_size(f, sizeof(f), fk * 1024); else snprintf(f, sizeof(f), "%u.%u GB", fk >> 20, ((fk >> 10) & 1023) * 10 >> 10);
        if (tk < 0x400000UL) fmt_size(t, sizeof(t), tk * 1024); else snprintf(t, sizeof(t), "%u.%u GB", tk >> 20, ((tk >> 10) & 1023) * 10 >> 10);
        snprintf(p->voltxt, sizeof(p->voltxt), "%s free of %s", f, t);
    }
    UnLock(lock);
}

void pane_status(Pane *p, char *buf, ULONG len)
{
    struct Node *n;
    ULONG nsel = 0, selsize = 0, nshown = 0, ndirs = 0, nfiles = 0, total = 0;
    char a[24], b[24];

    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        ZEntry *e = NULL;
        ULONG sel = 0;
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, LBNA_Selected, (ULONG)&sel, TAG_DONE);
        nshown++;
        if (e) {
            if (e->dtype > 0) ndirs++; else { nfiles++; total = total + e->size < total ? ~0UL : total + e->size; }
        }
        if (sel) {
            nsel++;
            if (e) selsize = selsize + e->size < selsize ? ~0UL : selsize + e->size;
        }
    }
    if (p->lst.error) {
        char err[80];
        Fault(p->lst.error, NULL, err, sizeof(err));
        snprintf(buf, len, "Cannot read %s: %s", p->path, err);
        return;
    }
    fmt_size(a, sizeof(a), total);
    if (p->srch) {
        char st[200];
        search_status(p, nshown, st, sizeof(st));
        if (nsel) {
            fmt_size(b, sizeof(b), selsize);
            snprintf(buf, len, "%u selected (%s)  |  %s", nsel, b, st);
        } else
            xstrlcpy(buf, st, len);
        return;
    }
    if (p->filter[0] && !nsel) {
        snprintf(buf, len, "%u of %u items match \"%s\"  |  %s",
                 nshown, (ULONG)p->lst.count, p->filter, p->voltxt);
        return;
    }
    if (nsel) {
        fmt_size(b, sizeof(b), selsize);
        snprintf(buf, len, "%u selected (%s)  |  %u items  |  %s",
                 nsel, b, nshown, p->voltxt);
    } else
        snprintf(buf, len, "%u items: %u folders, %u files (%s)  |  %s",
                 nshown, ndirs, nfiles, a, p->voltxt);
}

/* ------------------------------------------------------------------ */
/* notification                                                        */

void pane_notify_start(Pane *p)
{
    if (p->notifying || !p->path[0] || !znotifyport || p->rem || url_is_remote(p->path))
        return;
    memset(&p->nr, 0, sizeof(p->nr));
    p->nr.nr_Name = (STRPTR)(p->arc ? p->arc->path : p->path);
    p->nr.nr_Flags = NRF_SEND_MESSAGE;
    p->nr.nr_stuff.nr_Msg.nr_Port = znotifyport;
    p->nr.nr_UserData = (ULONG)p;
    if (StartNotify(&p->nr))
        p->notifying = TRUE;
}

void pane_notify_stop(Pane *p)
{
    if (p->notifying) {
        struct Node *n, *next;
        EndNotify(&p->nr);
        p->notifying = FALSE;
        /* what came before that and was not read yet points into this
         * pane, which may be gone when it is */
        Forbid();
        for (n = znotifyport->mp_MsgList.lh_Head; (next = n->ln_Succ); n = next)
            if (((struct NotifyMessage *)n)->nm_NReq == &p->nr) {
                Remove(n);
                ReplyMsg((struct Message *)n);
            }
        Permit();
    }
}

/* ------------------------------------------------------------------ */
/* history                                                             */

static void hist_push(Pane *p, const char *path)
{
    char *s;
    int i;

    if (p->hcount && !strcmp(p->hist[p->hpos], path))
        return;
    /* drop the forward part */
    for (i = p->hpos + 1; i < p->hcount; i++)
        FreeVec(p->hist[i]);
    if (p->hcount)
        p->hcount = p->hpos + 1;
    if (p->hcount == ZHIST_MAX) {
        FreeVec(p->hist[0]);
        memmove(&p->hist[0], &p->hist[1], (ZHIST_MAX - 1) * sizeof(char *));
        p->hcount--;
    }
    if ((s = AllocVec(strlen(path) + 1, MEMF_ANY))) {
        strcpy(s, path);
        p->hist[p->hcount] = s;
        p->hpos = p->hcount++;
    }
}

/* ------------------------------------------------------------------ */
/* navigation                                                          */

static BOOL canonical(const char *in, char *out, ULONG len, BOOL *isdir)
{
    BPTR lock;
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    BOOL ok = FALSE;

    if (!(lock = Lock((STRPTR)in, SHARED_LOCK)))
        return FALSE;
    if (Examine(lock, &fib)) {
        *isdir = fib.fib_DirEntryType > 0;
        ok = NameFromLock(lock, out, len);
    }
    UnLock(lock);
    return ok;
}

static void apply_listing(Pane *p, ZListing *nl)
{
    pane_detach(p);
    free_nodes(p);
    listing_free(&p->lst);
    p->lst = *nl;
    listing_sort(&p->lst, p->sortby, p->sortrev);
    build_nodes(p);
    p->sniffpos = p->typepos = 0;
    p->typetime = zmillis();
    p->cursor = p->anchor = -1;
    p->gen++;
}

static BOOL pane_go_local(Pane *p, const char *path, BOOL addhist);

static void fail(const char *what, const char *path, const char *why)
{
    char msg[ZPATH_MAX + 160];
    snprintf(msg, sizeof(msg), "%s \"%s\":\n%s", what, path, why);
    gui_message("Zorro", msg);
}

static void fail_dos(const char *what, const char *path, LONG err)
{
    char f[80];
    Fault(err, NULL, f, sizeof(f));
    fail(what, path, f);
}

static ZArc *open_archive(Pane *p, const char *path, BOOL quiet)
{
    LONG err;
    ZArc *a;
    if (p->arc && !Stricmp((STRPTR)p->arc->path, (STRPTR)path))
        return p->arc;                  /* already open */
    gui_busy(TRUE);
    a = arc_open(path, &err);
    gui_busy(FALSE);
    if (!a && !quiet) {
        if (!arc_available())
            deps_missing(DEP_XAD);
        else
            fail("Cannot open", path, arc_error(err));
    }
    return a;
}

/* ftp://... : reuse the pane's session when it is the same server */
static BOOL go_remote(Pane *p, const char *path, BOOL addhist)
{
    ZUrl u;
    ZRemote *f = NULL;
    ZListing nl;
    char err[160];
    LONG e;
    int tries;

    if (!url_parse(path, &u)) {
        fail("Cannot open", path, "This is not a valid address.");
        return FALSE;
    }
    if (rem_same(p->rem, &u))
        f = p->rem;
    gui_busy(TRUE);
    for (tries = 0; tries < 3; tries++) {
        if (!f) {
            if (!(f = rem_open(&u, err, sizeof(err)))) {
                if (!strncmp(err, "Login failed", 12) && tries < 2) {
                    char prompt[200];
                    snprintf(prompt, sizeof(prompt), "Password for %s@%s:", u.user, u.host);
                    u.pass[0] = 0;
                    gui_busy(FALSE);
                    if (!gui_ask_secret("Zorro - Connect", prompt, u.pass, sizeof(u.pass)))
                        return FALSE;
                    gui_busy(TRUE);
                    continue;
                }
                gui_busy(FALSE);
                /* missing software: say what is needed, not a bare error */
                if (!deps_have(DEP_TCPIP))
                    deps_missing(DEP_TCPIP);
                else if (!Stricmp((STRPTR)u.scheme, (STRPTR)"sftp") && !deps_have(DEP_AMISSL))
                    deps_missing(DEP_AMISSL);
                else
                    fail("Cannot connect to", u.host, err);
                return FALSE;
            }
            net_pass_put(&u);
        }
        listing_init(&nl);
        e = rem_list(f, u.path, &nl);
        if (!e)
            break;
        listing_free(&nl);
        if (f->lost) {
            /* the connection was lost: reconnect once */
            if (f != p->rem) rem_close(f);
            else { rem_close(p->rem); p->rem = NULL; }
            f = NULL;
            continue;
        }
        gui_busy(FALSE);
        fail("Cannot open", u.path, f->error);
        if (f != p->rem)
            rem_close(f);
        return FALSE;
    }
    if (!f) {
        gui_busy(FALSE);
        return FALSE;
    }
    pane_notify_stop(p);
    apply_listing(p, &nl);
    p->virt = VIRT_NONE;
    if (p->arc) {
        arc_close(p->arc);
        p->arc = NULL;
    }
    if (p->rem && p->rem != f)
        rem_close(p->rem);
    p->rem = f;
    url_format(&f->url, u.path, p->path, sizeof(p->path));
    if (addhist)
        hist_push(p, p->path);
    read_volume(p);
    grid_reload(p, TRUE);
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                       LISTBROWSER_Top, 0,
                       LISTBROWSER_Selected, -1,
                       TAG_DONE);
    p->dirty = FALSE;
    gui_busy(FALSE);
    gui_update_location();
    gui_update_status();
    return TRUE;
}

/* the remote path of a pane (or of an entry in it) */
void pane_remote_path(Pane *p, const char *name, char *out, ULONG len)
{
    ZUrl u;
    url_parse(p->path, &u);
    if (!name)
        xstrlcpy(out, u.path, len);
    else if (!strcmp(u.path, "/"))
        snprintf(out, len, "/%s", name);
    else
        snprintf(out, len, "%s/%s", u.path, name);
}

/* Go to a location: a folder, an archive file, a folder inside an
 * archive ("Work:x.lha/docs") or an FTP address. */
static BOOL go_virtual(Pane *p, int kind, BOOL addhist, const char *path)
{
    ZListing nl;
    char root[ZPATH_MAX], pat[64], text[64], url[ZPATH_MAX];
    if (kind == VIRT_SEARCH) {
        BPTR l;
        if (!search_parse(path, root, sizeof(root), pat, sizeof(pat))) {
            fail("Cannot search", path, "Give a folder and a name: search://Work:?name");
            return FALSE;
        }
        search_text(path, text, sizeof(text));
        if (!url_is_remote(root)) {
            char ap[ZPATH_MAX], inner[ZPATH_MAX];
            if ((l = Lock((STRPTR)root, SHARED_LOCK))) {
                BOOL ok = NameFromLock(l, root, sizeof(root));
                UnLock(l);
                if (!ok)
                    return FALSE;
            } else {
                LONG err = IoErr();
                if (!arc_split(root, ap, sizeof(ap), inner, sizeof(inner))) {
                    fail_dos("Cannot search", root, err);
                    return FALSE;
                }
            }
        }
        search_url(url, sizeof(url), root, pat, text);
    }
    gui_busy(TRUE);
    listing_init(&nl);
    if (kind == VIRT_SEARCH)
        rem_listing_begin(&nl);
    else
        virt_list(kind, &nl);
    pane_notify_stop(p);
    apply_listing(p, &nl);
    if (p->arc) {
        arc_close(p->arc);
        p->arc = NULL;
    }
    if (p->rem) {
        rem_close(p->rem);
        p->rem = NULL;
    }
    p->virt = kind;
    p->inner[0] = 0;
    xstrlcpy(p->path, kind == VIRT_SEARCH ? url : kind == VIRT_DEVICES ? VIRT_DEVICES_PATH : VIRT_DESKTOP_PATH,
             sizeof(p->path));
    if (kind == VIRT_SEARCH && !search_start(p, root, pat, text)) {
        gui_busy(FALSE);
        fail("Cannot search", root, "Not enough memory.");
        return FALSE;
    }
    if (addhist)
        hist_push(p, p->path);
    read_volume(p);
    grid_reload(p, TRUE);
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                       LISTBROWSER_Top, 0,
                       LISTBROWSER_Selected, -1,
                       TAG_DONE);
    p->dirty = FALSE;
    gui_busy(FALSE);
    gui_update_location();
    gui_update_status();
    return TRUE;
}

/* the full path of an entry: virtual views keep it in the entry */
void pane_entry_path(Pane *p, ZEntry *e, char *out, ULONG len)
{
    if (e->target)
        xstrlcpy(out, e->target, len);
    else
        path_join(out, len, p->path, e->name);
}

/* where the entry's icon is: "Vol:Disk" for a volume */
void entry_icon_path(Pane *p, ZEntry *e, char *out, ULONG len)
{
    pane_entry_path(p, e, out, len);
    if (e->kind == KIND_VOLUME)
        xstrlcpy(out + strlen(out), "Disk", len - strlen(out));
    else if ((e->flags & ZEF_LONEICON) && strlen(out) > 5)
        out[strlen(out) - 5] = 0;
}

BOOL pane_go(Pane *p, const char *path, BOOL addhist)
{
    int vk = virt_kind(path);
    /* another place: the filter ends (the bar closes, see gui.c) */
    if ((p->filter[0] || p->fshow) && Stricmp((STRPTR)path, (STRPTR)p->path)) {
        p->filter[0] = 0;
        p->fwild = FALSE;
        if (p->fshow)
            p->fclose = TRUE;
    }
    search_free(p);
    if (vk)
        return go_virtual(p, vk, addhist, path);
    if (url_is_remote(path))
        return go_remote(p, path, addhist);
    if (p->rem) {
        /* leaving the server */
        rem_close(p->rem);
        p->rem = NULL;
    }
    return pane_go_local(p, path, addhist);
}

/* A new window's folder, read before the window is there: its list is then
 * made and drawn once, full, not empty first. Only a folder on a hard disk
 * or in memory: with a slow drive the window must be seen first. FALSE:
 * pane_go() is still to be called, and tells what is wrong */
BOOL pane_preload(Pane *p, const char *path)
{
    static struct InfoData id __attribute__((aligned(4)));
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    BPTR lock;
    BOOL ok;
    if (virt_kind(path) || url_is_remote(path) || !(lock = Lock((STRPTR)path, SHARED_LOCK)))
        return FALSE;
    ok = Examine(lock, &fib) && fib.fib_DirEntryType > 0 && Info(lock, &id) &&
         (id.id_NumBlocks > 4000 ? id.id_DiskState != ID_WRITE_PROTECTED :
          IsFileSystem((STRPTR)path) && !Strnicmp((STRPTR)path, (STRPTR)"RAM:", 4));
    UnLock(lock);
    return ok && pane_go(p, path, TRUE);
}

static BOOL pane_go_local(Pane *p, const char *path, BOOL addhist)
{
    char canon[ZPATH_MAX], arcpath[ZPATH_MAX], inner[ZPATH_MAX];
    BOOL isdir = FALSE;
    ZArc *na = NULL;
    ZListing nl;
    LONG err;

    inner[0] = 0;
    if (canonical(path, canon, sizeof(canon), &isdir)) {
        if (!isdir) {
            if (!(na = open_archive(p, canon, FALSE)))
                return FALSE;
            xstrlcpy(arcpath, canon, sizeof(arcpath));
        }
    } else {
        LONG ioerr = IoErr();
        char ac[ZPATH_MAX];
        BOOL d2;
        if (!arc_split(path, arcpath, sizeof(arcpath), inner, sizeof(inner)) ||
            !canonical(arcpath, ac, sizeof(ac), &d2)) {
            fail_dos("Cannot open", path, ioerr);
            return FALSE;
        }
        xstrlcpy(arcpath, ac, sizeof(arcpath));
        if (!(na = open_archive(p, arcpath, FALSE)))
            return FALSE;
        if (!arc_has_dir(na, inner)) {
            if (na != p->arc)
                arc_close(na);
            fail_dos("Cannot open", path, ERROR_OBJECT_NOT_FOUND);
            return FALSE;
        }
    }

    DBG("go %s arc %x inner %s", canon, na, inner);
    gui_busy(TRUE);
    listing_init(&nl);
    err = na ? arc_list(na, inner, &nl) : listing_read(&nl, canon);
    DBG("read %d entries err %d", nl.count, err);
    if (err && nl.count == 0) {
        listing_free(&nl);
        if (na && na != p->arc)
            arc_close(na);
        gui_busy(FALSE);
        fail_dos("Cannot read", na ? path : canon, err);
        return FALSE;
    }

    pane_notify_stop(p);
    apply_listing(p, &nl);
    p->virt = VIRT_NONE;
    if (p->arc && p->arc != na)
        arc_close(p->arc);
    p->arc = na;
    xstrlcpy(p->inner, inner, sizeof(p->inner));
    if (na) {
        if (inner[0])
            path_join(p->path, sizeof(p->path), arcpath, inner);
        else
            xstrlcpy(p->path, arcpath, sizeof(p->path));
    } else
        xstrlcpy(p->path, canon, sizeof(p->path));
    if (addhist)
        hist_push(p, p->path);
    read_volume(p);
    grid_reload(p, TRUE);
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                       LISTBROWSER_Top, 0,
                       LISTBROWSER_Selected, -1,
                       TAG_DONE);
    memset(&p->ddate, 0, sizeof(p->ddate));
    pane_notify_start(p);
    p->dirty = FALSE;
    gui_busy(FALSE);
    gui_update_location();
    gui_update_status();
    return TRUE;
}

/* read the current location again (archives are re-read from disk) */
static LONG reread(Pane *p, ZListing *nl)
{
    if (p->virt)
        return virt_list(p->virt, nl);
    if (p->rem) {
        char rp[ZPATH_MAX];
        pane_remote_path(p, NULL, rp, sizeof(rp));
        return rem_list(p->rem, rp, nl);
    }
    if (url_is_remote(p->path))
        return ERROR_OBJECT_NOT_FOUND;  /* the connection was lost: not a drive called "ftp:" */
    if (p->arc) {
        LONG err;
        ZArc *na = arc_open(p->arc->path, &err);
        if (!na)
            return ERROR_OBJECT_NOT_FOUND;
        arc_close(p->arc);
        p->arc = na;
        if (!arc_has_dir(na, p->inner))
            return ERROR_OBJECT_NOT_FOUND;
        return arc_list(na, p->inner, nl);
    }
    return listing_read(nl, p->path);
}

/* re-read the current location, keeping selection and scroll position */
/* the small pictures of the files that did not change go to the new listing */
static void keep_thumbs(ZListing *old, ZListing *nl)
{
    ULONG i, k, n = 0, at = 0;
    ZEntry **v;
    for (i = 0; i < old->count; i++)
        n += (old->ent[i]->flags & ZEF_THUMBTRIED) != 0;
    if (!n || !(v = AllocVec(n * sizeof(*v), MEMF_ANY)))
        return;
    for (i = n = 0; i < old->count; i++)
        if (old->ent[i]->flags & ZEF_THUMBTRIED)
            v[n++] = old->ent[i];
    for (i = 0; i < nl->count; i++) {
        ZEntry *e = nl->ent[i];
        if (e->dtype > 0)
            continue;
        for (k = 0; k < n; k++) {
            ZEntry *o = v[at];
            if (o->size == e->size && o->name[0] == e->name[0] && !strcmp(o->name, e->name)) {
                if (!CompareDates(&o->date, &e->date) && o->thumb) {
                    e->thumb = o->thumb;
                    e->flags |= ZEF_THUMBTRIED;
                    o->thumb = NULL;
                }
                at = (at + 1) % n;
                break;
            }
            at = (at + 1) % n;
        }
    }
    FreeVec(v);
}

void pane_refresh(Pane *p, BOOL keepsel)
{
    ZListing nl;
    struct Node *n;
    char **sel = NULL;
    ULONG nsel = 0, i, top = 0;
    char curname[ZNAME_MAX] = "";
    ZEntry *cur;
    ULONG t0 = zmillis();

    if (!p->path[0])
        return;
    if (p->virt == VIRT_SEARCH) {
        char again[ZPATH_MAX];
        xstrlcpy(again, p->path, sizeof(again));
        pane_go(p, again, FALSE);
        return;
    }
    listing_init(&nl);
    if (reread(p, &nl) && nl.count == 0) {
        listing_free(&nl);
        /* the directory is gone: go to the parent */
        {
            char up[ZPATH_MAX];
            xstrlcpy(up, p->path, sizeof(up));
            if (path_parent(up))
                pane_go(p, up, TRUE);
        }
        return;
    }

    if (keepsel) {
        if (p->lb)
            GetAttr(LISTBROWSER_Top, p->lb, &top);
        if ((cur = pane_cursor(p)))
            xstrlcpy(curname, cur->name, sizeof(curname));
        nsel = pane_selected_count(p);
        if (nsel && (sel = AllocVec(nsel * sizeof(char *), MEMF_ANY | MEMF_CLEAR))) {
            i = 0;
            for (n = p->lbnodes.lh_Head; n->ln_Succ && i < nsel; n = n->ln_Succ)
                if (node_selected(n)) {
                    ZEntry *e = NULL;
                    GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, TAG_DONE);
                    if (e && (sel[i] = AllocVec(strlen(e->name) + 1, MEMF_ANY)))
                        strcpy(sel[i++], e->name);
                }
            nsel = i;
        } else
            nsel = 0;
    }

    keep_thumbs(&p->lst, &nl);
    apply_listing(p, &nl);

    /* restore selection */
    if (nsel) {
        /* in the same order as before, most likely: the next one is
         * looked for where the last one was found */
        ULONG at = 0, k;
        for (i = 0; i < p->lst.count; i++) {
            ZEntry *e = p->lst.ent[i];
            if (!e->lbnode)
                continue;
            for (k = 0; k < nsel; k++) {
                char *s = sel[at];
                if (s[0] == e->name[0] && !strcmp(s, e->name)) {
                    SetListBrowserNodeAttrs(e->lbnode, LBNA_Selected, TRUE, TAG_DONE);
                    at = (at + 1) % nsel;
                    break;
                }
                at = (at + 1) % nsel;
            }
        }
        for (i = 0; i < nsel; i++)
            if (sel[i]) FreeVec(sel[i]);
    }
    if (sel)
        FreeVec(sel);

    read_volume(p);
    if (curname[0]) {
        LONG i2 = 0;
        for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i2++) {
            ZEntry *e = node_entry(n);
            if (e && !strcmp(e->name, curname)) { p->cursor = p->anchor = i2; break; }
        }
    }
    grid_reload(p, FALSE);
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                       LISTBROWSER_Top, top,
                       TAG_DONE);
    p->dirty = FALSE;
    gui_update_status();
    p->read_at = zticks;
    p->read_cost = zmillis() - t0;
}

void pane_back(Pane *p)
{
    if (p->hpos > 0) {
        p->hpos--;
        if (!pane_go(p, p->hist[p->hpos], FALSE))
            p->hpos++;
    }
}

void pane_forward(Pane *p)
{
    if (p->hpos + 1 < p->hcount) {
        p->hpos++;
        if (!pane_go(p, p->hist[p->hpos], FALSE))
            p->hpos--;
    }
}

void pane_parent(Pane *p)
{
    char up[ZPATH_MAX], child[ZNAME_MAX];
    BPTR lock, parent;

    xstrlcpy(child, path_file(p->path), sizeof(child));
    up[0] = 0;
    if (p->virt == VIRT_SEARCH) {
        char root[ZPATH_MAX], pat[64];
        if (search_parse(p->path, root, sizeof(root), pat, sizeof(pat)))
            pane_go(p, root, TRUE);
        return;
    }
    if (p->virt)
        return;
    if (p->rem) {
        ZUrl u;
        char rp[ZPATH_MAX];
        url_parse(p->path, &u);
        if (!strcmp(u.path, "/"))
            return;
        xstrlcpy(rp, u.path, sizeof(rp));
        path_parent(rp);
        if (!rp[0]) strcpy(rp, "/");
        url_format(&p->rem->url, rp, up, sizeof(up));
        if (pane_go(p, up, TRUE) && child[0])
            select_name(p, child);
        return;
    }
    if (!p->arc && (lock = Lock(p->path, SHARED_LOCK))) {
        if ((parent = ParentDir(lock))) {
            NameFromLock(parent, up, sizeof(up));
            UnLock(parent);
        }
        UnLock(lock);
    }
    if (!up[0]) {
        xstrlcpy(up, p->path, sizeof(up));
        if (!path_parent(up)) {
            /* the root of a volume: up is the list of drives */
            char vol[ZNAME_MAX];
            LONG n = 0;
            if (p->arc)
                return;
            while (p->path[n] && p->path[n] != ':' && n < (LONG)sizeof(vol) - 1) {
                vol[n] = p->path[n];
                n++;
            }
            vol[n] = 0;
            {
                /* show the volume's real name, not the device or assign */
                BPTR l = Lock(p->path, SHARED_LOCK);
                if (l) {
                    char full[ZPATH_MAX];
                    if (NameFromLock(l, full, sizeof(full))) {
                        n = 0;
                        while (full[n] && full[n] != ':' && n < (LONG)sizeof(vol) - 1) {
                            vol[n] = full[n];
                            n++;
                        }
                        vol[n] = 0;
                    }
                    UnLock(l);
                }
            }
            if (pane_go(p, VIRT_DEVICES_PATH, TRUE))
                select_name(p, vol);
            return;
        }
    }
    if (pane_go(p, up, TRUE) && child[0])
        select_name(p, child);
}

/* the folder of full, with full selected (search results) */
BOOL pane_reveal(Pane *p, const char *full)
{
    char dir[ZPATH_MAX];
    xstrlcpy(dir, full, sizeof(dir));
    if (!path_parent(dir) || !pane_go(p, dir, TRUE))
        return FALSE;
    select_name(p, path_file(full));
    gui_update_status();
    return TRUE;
}

void pane_set_sort(Pane *p, int by)
{
    if (p->sortby == by)
        p->sortrev = !p->sortrev;
    else {
        p->sortby = by;
        p->sortrev = FALSE;
    }
    pane_detach(p);
    listing_sort(&p->lst, p->sortby, p->sortrev);
    p->sniffpos = p->typepos = 0;       /* another order: look for unknown ones from the top */
    {
        /* reorder the existing nodes to match, keeping their selection */
        ULONG i;
        struct List tmp;
        NewList(&tmp);
        for (i = 0; i < p->lst.count; i++) {
            struct Node *n = p->lst.ent[i]->lbnode;
            if (n) {
                Remove(n);
                AddTail(&tmp, n);
            }
        }
        while (!IsListEmpty(&tmp))
            AddTail(&p->lbnodes, RemHead(&tmp));
    }
    grid_reload(p, FALSE);
    if (p->lb)
        SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                       LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                       LISTBROWSER_SortColumn, p->sortby + 1,
                       TAG_DONE);
}

/* ------------------------------------------------------------------ */
/* opening                                                             */

/* Files from servers and archives are opened from a copy in T:Zorro, that
 * is in RAM most often. The program that shows one may start later and
 * read it later, so a copy stays for ten minutes; one that is in use then
 * cannot be deleted, and stays until the next time. */
#define TEMPS     32
#define TEMP_TIME 6000                  /* ticks of 100 ms */
static struct { char *path; ULONG when; } temps[TEMPS];

void temp_reap(BOOL all)
{
    int i;
    for (i = 0; i < TEMPS; i++)
        if (temps[i].path && (all || zticks - temps[i].when > TEMP_TIME)) {
            if (!DeleteFile((STRPTR)temps[i].path) && IoErr() == ERROR_OBJECT_IN_USE && !all) {
                temps[i].when = zticks;
                continue;
            }
            FreeVec(temps[i].path);
            temps[i].path = NULL;
        }
}

/* the path for a copy of the file name (the last part of a path) */
void temp_path(const char *name, char *out, ULONG len)
{
    char n[ZNAME_MAX], *s;
    BPTR l;
    int i;
    if ((l = CreateDir((STRPTR)"T:Zorro")))
        UnLock(l);
    temp_reap(FALSE);
    s = strrchr(name, '/');
    xstrlcpy(n, s ? s + 1 : name, sizeof(n));
    for (s = n; *s; s++)
        if (*s == ':')
            *s = '_';
    path_join(out, len, "T:Zorro", n);
    for (i = 0; i < TEMPS; i++)
        if (temps[i].path && !Stricmp((STRPTR)temps[i].path, (STRPTR)out)) {
            temps[i].when = zticks;
            return;
        }
    for (i = 0; i < TEMPS && temps[i].path; i++)
        ;
    if (i < TEMPS && (temps[i].path = AllocVec(strlen(out) + 1, MEMF_ANY))) {
        strcpy(temps[i].path, out);
        temps[i].when = zticks;
    }
}

/* a file found by a search on a server or in an archive, copied to
 * T:Zorro; out gets its path */
static BOOL fetch_result(const char *full, char *out, ULONG len)
{
    BPTR fh;
    BOOL ok = FALSE, abort = FALSE;
    char err[160] = "The archive may be damaged.";
    gui_busy(TRUE);
    if (url_is_remote(full)) {
        ZUrl u;
        ZRemote *r;
        ULONG bytes = 0;
        if (url_parse(full, &u) && (r = rem_open(&u, err, sizeof(err)))) {
            temp_path(u.path, out, len);
            if ((fh = Open((STRPTR)out, MODE_NEWFILE))) {
                ok = rem_get(r, u.path, fh, NULL, &abort, &bytes) == 0;
                Close(fh);
                if (!ok) {
                    DeleteFile((STRPTR)out);
                    xstrlcpy(err, r->error, sizeof(err));
                }
            }
            rem_close(r);
        }
    } else {
        char ap[ZPATH_MAX], inner[ZPATH_MAX];
        LONG e;
        ZArc *a;
        if (arc_split(full, ap, sizeof(ap), inner, sizeof(inner)) && (a = arc_open(ap, &e))) {
            ok = arc_extract_temp(a, inner, out, len);
            arc_close(a);
        }
    }
    gui_busy(FALSE);
    if (!ok)
        fail("Cannot open", full, err);
    return ok;
}

static void open_entry(Pane *p, ZEntry *e)
{
    char full[ZPATH_MAX];
    pane_entry_path(p, e, full, sizeof(full));
    if (e->dtype > 0) {
        pane_go(p, full, TRUE);
        return;
    }
    if (search_foreign(p)) {
        /* found on a server or in an archive: a copy in T: */
        char tmp[ZPATH_MAX];
        if (!fetch_result(full, tmp, sizeof(tmp)))
            return;
        xstrlcpy(full, tmp, sizeof(full));
    } else if (p->rem) {
        /* download to T: and open that */
        char rp[ZPATH_MAX], tmp[ZPATH_MAX];
        BOOL abort = FALSE;
        ULONG bytes = 0;
        BPTR fh;
        temp_path(e->name, tmp, sizeof(tmp));
        pane_remote_path(p, e->name, rp, sizeof(rp));
        gui_busy(TRUE);
        if ((fh = Open((STRPTR)tmp, MODE_NEWFILE))) {
            LONG err = rem_get(p->rem, rp, fh, NULL, &abort, &bytes);
            Close(fh);
            gui_busy(FALSE);
            if (err) {
                DeleteFile((STRPTR)tmp);
                fail("Cannot download", e->name, p->rem->error);
                return;
            }
        } else {
            gui_busy(FALSE);
            return;
        }
        xstrlcpy(full, tmp, sizeof(full));
    } else if (p->arc) {
        /* extract to T: and open that */
        char tmp[ZPATH_MAX], inner[ZPATH_MAX];
        if (p->inner[0])
            snprintf(inner, sizeof(inner), "%s/%s", p->inner, e->name);
        else
            xstrlcpy(inner, e->name, sizeof(inner));
        gui_busy(TRUE);
        if (!arc_extract_temp(p->arc, inner, tmp, sizeof(tmp))) {
            gui_busy(FALSE);
            fail("Cannot extract", e->name, "The archive may be damaged.");
            return;
        }
        gui_busy(FALSE);
        xstrlcpy(full, tmp, sizeof(full));
    } else if (e->kind == KIND_DISKIMAGE && arc_is_mountable(e->name)) {
        /* ADF/HDF: mount with DAControl and show the disk */
        char vol[16];
        gui_busy(TRUE);
        if (arc_mount_image(full, vol, sizeof(vol))) {
            gui_busy(FALSE);
            places_refresh();
            pane_go(p, vol, TRUE);
            return;
        }
        gui_busy(FALSE);
    } else if ((e->kind == KIND_ARCHIVE || e->kind == KIND_DISKIMAGE) && !arc_available() &&
               !(e->flags & ZEF_HASINFO)) {
        /* no XAD, and no icon that names a program for it */
        deps_missing(DEP_XAD);
        return;
    } else if ((e->kind == KIND_ARCHIVE || e->kind == KIND_DISKIMAGE) && arc_available()) {
        /* browse archives and disk images like folders */
        ZArc *a = open_archive(p, full, TRUE);
        if (a) {
            if (a != p->arc)
                arc_close(a);
            pane_go(p, full, TRUE);
            return;
        }
    }
    if (strlen(full) > 7 && !Stricmp((STRPTR)full + strlen(full) - 7, (STRPTR)".ztheme")) {
        gui_install_theme(full);
        return;
    }
    if (is_module(full)) {
        gui_flash("This is a part that programs use: it cannot be started");
        return;
    }
    if (e->flags & ZEF_LONEICON)
        full[strlen(full) - 5] = 0;             /* it opens by the name without .info */
    /* exactly what a double-click on Workbench would do */
    if (!wb_open((const char *)full, NULL)) {
        char msg[ZPATH_MAX + 64];
        snprintf(msg, sizeof(msg), "Workbench could not open\n\"%s\".", e->name);
        gui_message("Zorro", msg);
    }
}

/* open with Workbench even if Zorro could browse it */
void pane_open_wb(Pane *p)
{
    ZEntry *e = pane_cursor(p);
    char full[ZPATH_MAX];
    if (!e)
        return;
    if (p->arc || p->rem || search_foreign(p)) {
        gui_flash("Workbench opens only files on a disk");
        return;
    }
    pane_entry_path(p, e, full, sizeof(full));
    if (is_module(full)) {
        gui_flash("This is a part that programs use: it cannot be started");
        return;
    }
    if (e->flags & ZEF_LONEICON)
        full[strlen(full) - 5] = 0;
    wb_open((const char *)full, NULL);
}

void pane_open_selected(Pane *p)
{
    struct Node *n;
    ZEntry *files[16];
    int nf = 0, i;
    ULONG gen;
    ZEntry *dir = NULL, *cur = pane_cursor(p);

    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        ZEntry *e = NULL;
        if (!node_selected(n))
            continue;
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, TAG_DONE);
        if (!e) continue;
        if (e->dtype > 0) { if (!dir) dir = e; }
        else if (nf < 16) files[nf++] = e;
    }
    if (!dir && !nf && cur) {
        if (cur->dtype > 0) dir = cur; else files[nf++] = cur;
    }
    /* (one that is shown here, like an archive, replaces the listing the
     * others are in) */
    gen = p->gen;
    for (i = 0; i < nf && p->gen == gen; i++)
        open_entry(p, files[i]);
    if (dir && !nf)
        open_entry(p, dir);           /* entering a folder replaces the listing */
}

/* ------------------------------------------------------------------ */
/* idle work: refine kinds of unknown files, a few per call            */

/* find the types of files by their contents, for up to IDLE_MS per
 * tick; only what changed is drawn again */
void pane_idle(Pane *p)
{
    ZEntry *changed[64];
    ULONG nchanged = 0, t0;

    if (p->arc || p->rem)
        return;
    if (search_running(p))
        search_step(p, IDLE_MS);
    t0 = zmillis();

    while (p->sniffpos < p->lst.count && nchanged < 64 && zmillis() - t0 < IDLE_MS) {
        ZEntry *e = p->lst.ent[p->sniffpos++];
        if (e->kind != KIND_FILE || (e->flags & ZEF_SNIFFED))
            continue;
        if (search_foreign(p))
            continue;                   /* not files that can be opened */
        if (e->target) {
            /* virtual view: sniff in the entry's own folder */
            char d[ZPATH_MAX];
            xstrlcpy(d, e->target, sizeof(d));
            if (!path_parent(d) || !sniff_kind(e, d) || e->kind == KIND_FILE || !e->lbnode)
                continue;
            changed[nchanged++] = e;
        } else if (sniff_kind(e, p->path) && e->kind != KIND_FILE && e->lbnode)
            changed[nchanged++] = e;
    }
    {
        ULONG i;
        for (i = 0; i < nchanged; i++)
            changed[i]->retyped = TRUE;
    }
    if (p->grid) {
        ULONG i;
        for (i = 0; i < nchanged; i++)
            grid_redraw_entry(p, changed[i]);
    }
    /* the Type column, also while the icon view shows: a switch to the
     * list view uses these nodes. The list is drawn whole, so not at
     * every tick: when all are known, or each second */
    if (p->typepos < p->sniffpos &&
        (p->sniffpos >= p->lst.count || zmillis() - p->typetime > 1000)) {
        ULONG top = 0, i = p->typepos;
        BOOL off = FALSE;
        for (; i < p->sniffpos && i < p->lst.count; i++) {
            ZEntry *e = p->lst.ent[i];
            if (!e->retyped)
                continue;
            e->retyped = FALSE;
            if (!e->lbnode)
                continue;
            if (p->lb && !off) {
                GetAttr(LISTBROWSER_Top, p->lb, &top);
                pane_detach(p);
                off = TRUE;
            }
            SetListBrowserNodeAttrs(e->lbnode, LBNA_Column, 3,
                                    LBNCA_Text, (ULONG)kind_name(e->kind), TAG_DONE);
        }
        p->typepos = p->sniffpos;
        if (off)
            SetGadgetAttrs((struct Gadget *)p->lb, p->ctx->win, NULL,
                           LISTBROWSER_Labels, (ULONG)&p->lbnodes,
                           LISTBROWSER_Top, top, TAG_DONE);
        p->typetime = zmillis();
    }
}

/* ------------------------------------------------------------------ */
/* polling fallback for file systems without notification             */

static BOOL dir_date(const char *path, struct DateStamp *ds)
{
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    BOOL ok = FALSE;
    if (l) {
        if (Examine(l, &fib)) {
            *ds = fib.fib_Date;
            ok = TRUE;
        }
        UnLock(l);
    }
    return ok;
}

void pane_poll(Pane *p)
{
    struct DateStamp ds;
    if (!p->path[0] || p->rem || p->virt || url_is_remote(p->path))
        return;
    if (dir_date(p->arc ? p->arc->path : p->path, &ds) && CompareDates(&ds, &p->ddate) != 0) {
        if (p->ddate.ds_Days || p->ddate.ds_Minute || p->ddate.ds_Tick)
            pane_refresh(p, TRUE);
        p->ddate = ds;
    }
}
