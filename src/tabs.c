/*
 * Zorro - tabs in a pane.
 *
 * A pane shows one tab at a time. The shown tab's state is the pane itself
 * (path, listing, history, connection); a hidden tab keeps only where it
 * is, its history, its view and sort order, and its server connection or
 * archive, so going back to it needs no new login. Switching moves that
 * state out of the pane into tab[curtab] and the other tab's in, then
 * reads the folder again (so it is never stale).
 */
#include <exec/memory.h>
#include <gadgets/clicktab.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/clicktab.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "net.h"
#include "archive.h"

static char *xstrdup(const char *s)
{
    char *d = AllocVec(strlen(s) + 1, MEMF_ANY);
    if (d)
        strcpy(d, s);
    return d;
}

/* free what a hidden tab holds */
static void tab_clear(ZTab *t)
{
    int i;
    if (t->path)
        FreeVec(t->path);
    for (i = 0; i < t->hcount; i++)
        if (t->hist[i])
            FreeVec(t->hist[i]);
    if (t->rem)
        rem_close(t->rem);
    if (t->arc)
        arc_close(t->arc);
    memset(t, 0, sizeof(*t));
}

void tabs_init(Pane *p)
{
    memset(p->tab, 0, sizeof(p->tab));
    p->ntabs = 1;
    p->curtab = 0;
    NewList(&p->tablist[0]);
    NewList(&p->tablist[1]);
    p->tlcur = 0;
    p->tabbar = NULL;
    p->tabgrp = NULL;
}

static void free_nodes(struct List *l)
{
    struct Node *n;
    if (!l->lh_Head)
        return;
    while ((n = RemHead(l)))
        FreeClickTabNode(n);
}

void tabs_free_list(Pane *p)
{
    free_nodes(&p->tablist[0]);
    free_nodes(&p->tablist[1]);
}

void tabs_free(Pane *p)
{
    int i;
    for (i = 0; i < p->ntabs; i++)
        if (i != p->curtab)
            tab_clear(&p->tab[i]);
    tabs_free_list(p);
    p->ntabs = 1;
    p->curtab = 0;
    memset(p->tab, 0, sizeof(p->tab));
}

/* a short name for a location: its folder, the volume at a root, the
 * server at the top of one */
void tab_label(const char *path, char *out, ULONG len)
{
    const char *f;
    int vk = virt_kind(path);
    if (vk == VIRT_SEARCH) {
        char root[ZPATH_MAX], pat[64];
        if (search_parse(path, root, sizeof(root), pat, sizeof(pat)))
            snprintf(out, len, "Search: %.12s", pat);
        else
            xstrlcpy(out, "Search", len);
        return;
    }
    if (vk) {
        xstrlcpy(out, vk == VIRT_DEVICES ? "Devices" : "Desktop", len);
        return;
    }
    if (url_is_remote(path)) {
        ZUrl u;
        if (url_parse(path, &u)) {
            char rp[ZPATH_MAX];
            ULONG l;
            xstrlcpy(rp, u.path, sizeof(rp));
            l = strlen(rp);
            if (l > 1 && rp[l - 1] == '/')
                rp[l - 1] = 0;
            f = strrchr(rp, '/');
            xstrlcpy(out, f && f[1] ? f + 1 : u.host, len);
            return;
        }
    }
    f = path_file(path);
    if (f[0])
        xstrlcpy(out, f, len);
    else {
        /* "Work:" -> "Work" */
        ULONG n = 0;
        while (path[n] && path[n] != ':' && n < len - 1) {
            out[n] = path[n];
            n++;
        }
        out[n] = 0;
        if (!n)
            xstrlcpy(out, path, len);
    }
    /* long names are cut, with an ellipsis */
    if (strlen(out) > 20) {
        out[18] = '.';
        out[19] = '.';
        out[20] = 0;
    }
}

/* refresh the labels from the locations; TRUE if one changed */
BOOL tabs_labels(Pane *p)
{
    int i;
    BOOL changed = FALSE;
    for (i = 0; i < p->ntabs; i++) {
        char l[32];
        const char *path = i == p->curtab ? p->path : p->tab[i].path;
        tab_label(path ? path : "", l, sizeof(l));
        if (strcmp(l, p->tab[i].label)) {
            strcpy(p->tab[i].label, l);
            changed = TRUE;
        }
    }
    return changed;
}

/* clicktab.gadget (3.2) copies the labels and loses memory each time it is
 * given its list again, so a change makes a new gadget with a new list:
 * built here into the spare list, made current by tabs_commit() once the
 * old gadget is gone */
struct List *tabs_build_list(Pane *p)
{
    struct List *l = &p->tablist[p->tlcur ^ 1];
    int i;
    free_nodes(l);
    tabs_labels(p);
    for (i = 0; i < p->ntabs; i++) {
        struct Node *n = AllocClickTabNode(
            TNA_Text, (ULONG)p->tab[i].label,
            TNA_Number, i,
            TNA_CloseGadget, TRUE,
            TAG_DONE);
        if (n)
            AddTail(l, n);
    }
    return l;
}

void tabs_commit(Pane *p)
{
    free_nodes(&p->tablist[p->tlcur]);
    p->tlcur ^= 1;
}

/* move the pane's own state into hidden tab t */
static BOOL stash(Pane *p, ZTab *t)
{
    if (!(t->path = xstrdup(p->path)))
        return FALSE;
    t->view = p->view;
    t->sortby = p->sortby;
    t->sortrev = p->sortrev;
    memcpy(t->hist, p->hist, sizeof(t->hist));
    t->hcount = p->hcount;
    t->hpos = p->hpos;
    memset(p->hist, 0, sizeof(p->hist));
    p->hcount = p->hpos = 0;
    t->rem = p->rem;
    t->arc = p->arc;
    p->rem = NULL;
    p->arc = NULL;
    return TRUE;
}

/* and back: the history, connection and archive go to the pane */
static void unstash(Pane *p, ZTab *t)
{
    /* the pane's own were stashed (or freed) before */
    memcpy(p->hist, t->hist, sizeof(p->hist));
    p->hcount = t->hcount;
    p->hpos = t->hpos;
    if (p->rem && p->rem != t->rem)
        rem_close(p->rem);
    if (p->arc && p->arc != t->arc)
        arc_close(p->arc);
    p->rem = t->rem;
    p->arc = t->arc;
    p->sortby = t->sortby;
    p->sortrev = t->sortrev;
    memset(t->hist, 0, sizeof(t->hist));
    t->hcount = t->hpos = 0;
    t->rem = NULL;
    t->arc = NULL;
    if (t->path)
        FreeVec(t->path);
    t->path = NULL;
}

/* show tab k */
BOOL tab_select(Pane *p, int k)
{
    ZTab *cur, *t;
    char path[ZPATH_MAX];
    int oldview = p->view, oldk = p->curtab;
    BOOL ok, q;

    if (k < 0 || k >= p->ntabs || k == p->curtab)
        return FALSE;
    cur = &p->tab[p->curtab];
    t = &p->tab[k];
    if (!t->path || !stash(p, cur))
        return FALSE;
    xstrlcpy(path, t->path, sizeof(path));
    {
        int v = t->view;
        unstash(p, t);
        p->curtab = k;
        /* a folder that is gone: no requester, its parent or SYS: */
        q = zrexx_quiet;
        zrexx_quiet = TRUE;
        ok = pane_go(p, path, FALSE);
        if (!ok && !url_is_remote(path)) {
            char up[ZPATH_MAX];
            xstrlcpy(up, path, sizeof(up));
            while (!ok && path_parent(up))
                ok = pane_go(p, up, TRUE);
            if (!ok)
                ok = pane_go(p, "SYS:", TRUE);
        }
        zrexx_quiet = q;
        if (!ok) {
            /* stay where we were: the pane still shows tab oldk */
            stash(p, t);
            if (t->path)
                FreeVec(t->path);
            t->path = xstrdup(path);
            t->view = v;
            unstash(p, cur);
            p->curtab = oldk;
            gui_tabs_changed(p, FALSE);
            return FALSE;
        }
        p->view = v;
    }
    gui_tabs_changed(p, p->view != oldview);
    return TRUE;
}

/* a new tab after the current one; show = switch to it, else it waits
 * (opened in the background, like a middle click in a web browser) */
BOOL tab_new(Pane *p, const char *path, BOOL show)
{
    ZTab *t;
    int k = p->curtab + 1, i;
    BOOL relayout = p->ntabs == 1;      /* the tab bar appears */

    if (p->ntabs >= ZTABS_MAX) {
        gui_flash("No more tabs: close one first");
        return FALSE;
    }
    for (i = p->ntabs; i > k; i--)
        p->tab[i] = p->tab[i - 1];
    t = &p->tab[k];
    memset(t, 0, sizeof(*t));
    t->view = p->view;
    t->sortby = p->sortby;
    t->sortrev = p->sortrev;
    if (!(t->path = xstrdup(path)) || !(t->hist[0] = xstrdup(path))) {
        tab_clear(t);
        for (i = k; i < p->ntabs; i++)
            p->tab[i] = p->tab[i + 1];
        memset(&p->tab[p->ntabs], 0, sizeof(ZTab));
        return FALSE;
    }
    t->hcount = 1;
    t->hpos = 0;
    p->ntabs++;
    if (show && tab_select(p, k))
        return TRUE;
    gui_tabs_changed(p, relayout);
    return TRUE;
}

void tab_close(Pane *p, int k)
{
    int i;
    if (k < 0 || k >= p->ntabs || p->ntabs < 2)
        return;
    if (k == p->curtab) {
        /* show the one to the right, or the left at the end */
        int n = k + 1 < p->ntabs ? k + 1 : k - 1;
        if (!tab_select(p, n))
            return;
    }
    tab_clear(&p->tab[k]);
    for (i = k; i < p->ntabs - 1; i++)
        p->tab[i] = p->tab[i + 1];
    memset(&p->tab[p->ntabs - 1], 0, sizeof(ZTab));
    p->ntabs--;
    if (p->curtab > k)
        p->curtab--;
    gui_tabs_changed(p, p->ntabs == 1);   /* the bar goes away */
}

void tab_cycle(Pane *p, int d)
{
    if (p->ntabs > 1)
        tab_select(p, (p->curtab + d + p->ntabs) % p->ntabs);
}
