/*
 * Zorro - Reopen Windows at Start: the open windows with their panes and
 * tabs, kept in ENVARC:Zorro/Session. Off until the user turns it on.
 *
 * An Amiga is usually just switched off, so waiting for Quit is not enough:
 * the file is written a few seconds after the windows stop changing, to
 * another name first, so a reset in between leaves the old one whole.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "zorro.h"
#include "net.h"
#include "desktop.h"

#define S_FILE "ENVARC:Zorro/Session"
#define S_NEW  "ENVARC:Zorro/Session.new"
#define S_PLACES 8              /* windows whose place on other screens is known */

typedef struct {
    int  view, sort, rev;
    char path[ZPATH_MAX];
} STab;

typedef struct {
    int  n, cur;
    STab t[ZTABS_MAX];
} SPane;

typedef struct {
    int   x, y, w, h, split, active;
    SPane pane[ZPANES];
} SWin;

static ULONG saved, last;       /* hash of the state in the file, and 5 s ago */
static BOOL  failed;

/* one line: into the hash, and the file if there is one */
static BOOL put(BPTR fh, ULONG *hash, const char *line)
{
    const char *s;
    for (s = line; *s; s++)
        *hash = *hash * 33 + (UBYTE)*s;
    return !fh || FPuts(fh, (STRPTR)line) == 0;
}

/* only what can be opened again without asking for anything */
static BOOL keepable(const char *path, BOOL arc)
{
    BOOL image = (path[0] == 'D' || path[0] == 'd') && (path[1] == 'A' || path[1] == 'a') &&
                 path[2] >= '0' && path[2] <= '9' && path[3] == ':';
    return path[0] && !arc && !image && !url_is_remote(path) &&
           virt_kind(path) != VIRT_SEARCH && !strpbrk(path, "\n");
}

static BOOL emit(BPTR fh, ULONG *hash)
{
    static char line[ZPATH_MAX + 64];
    ZWinCtx *c;
    BOOL ok = TRUE;
    int i, k;
    *hash = 5381;
    if (zscr) {
        snprintf(line, sizeof(line), "Screen=%ld,%ld\n", (long)zscr->Width, (long)zscr->Height);
        ok &= put(fh, hash, line);
    }
    for (c = zwins; c; c = c->next) {
        if (!c->win)                    /* iconified: not at start */
            continue;
        snprintf(line, sizeof(line), "Window=%ld,%ld,%ld,%ld,%ld,%ld\n",
                 (long)c->win->LeftEdge, (long)c->win->TopEdge, (long)c->win->Width,
                 (long)c->win->Height, (long)c->split, (long)c->active);
        ok &= put(fh, hash, line);
        for (i = 0; i < (c->split == SPLIT_NONE ? 1 : ZPANES); i++) {
            Pane *p = &c->pane[i];
            for (k = 0; k < p->ntabs; k++) {
                BOOL cur = k == p->curtab;
                ZTab *t = &p->tab[k];
                const char *path = cur ? p->path : t->path ? t->path : "";
                if (!keepable(path, cur ? p->arc != NULL : t->arc != NULL))
                    continue;
                snprintf(line, sizeof(line), "Tab=%ld,%ld,%ld,%ld,%ld,%s\n", (long)i, (long)cur,
                         (long)(cur ? p->view : t->view), (long)(cur ? p->sortby : t->sortby),
                         (long)(cur ? p->sortrev : t->sortrev), path);
                ok &= put(fh, hash, line);
            }
        }
    }
    return ok;
}

/* the same boxes, for when the screen is of another size in between */
static void keep_boxes(void)
{
    ZLayout l[S_PLACES];
    ZWinCtx *c;
    int n = 0;
    for (c = zwins; c && n < S_PLACES; c = c->next) {
        if (!c->win)
            continue;
        l[n].x = c->win->LeftEdge; l[n].y = c->win->TopEdge;
        l[n].w = c->win->Width; l[n].h = c->win->Height;
        l[n].split = c->split;
        l[n++].preview = FALSE;
    }
    if (n)
        layout_put(1, S_PLACES, l, n);
}

void session_save(void)
{
    ULONG h;
    BPTR fh, l;
    BOOL ok;
    if (!zprefs.session)
        return;
    emit(0, &h);
    if (h == saved)
        return;
    if ((l = CreateDir((STRPTR)"ENVARC:Zorro"))) UnLock(l);
    if (!(fh = Open((STRPTR)S_NEW, MODE_NEWFILE))) {
        failed = TRUE;                  /* write protected: do not try for ever */
        return;
    }
    ok = FPuts(fh, (STRPTR)"# Zorro: windows to open at start\n") == 0;
    ok &= emit(fh, &h);
    ok = Close(fh) && ok;
    if (ok) {
        DeleteFile((STRPTR)S_FILE);
        ok = Rename((STRPTR)S_NEW, (STRPTR)S_FILE);
    } else
        DeleteFile((STRPTR)S_NEW);
    if (ok) {
        saved = h;
        keep_boxes();
    }
    else
        failed = TRUE;
}

/* every 5 s: save once the windows are the same as 5 s ago */
void session_tick(void)
{
    ULONG h;
    if (!zprefs.session || failed)
        return;
    emit(0, &h);
    if (h == last && h != saved)
        session_save();
    last = h;
}

void session_enable(BOOL on)
{
    zprefs.session = on;
    failed = FALSE;
    saved = 0;
    if (on)
        session_save();
    else
        DeleteFile((STRPTR)S_FILE);
}

static BOOL there(const char *path)
{
    BPTR l;
    if (virt_kind(path))
        return TRUE;
    if (!(l = Lock((STRPTR)path, SHARED_LOCK)))
        return FALSE;
    UnLock(l);
    return TRUE;
}

/* the file is of a screen of sw x sh: where was this window on one like this? */
static void other_screen(SWin *s, int place, int sw, int sh)
{
    ZLayout l;
    if (!s->w || !sw || (sw == zscr->Width && sh == zscr->Height))
        return;
    if (place > S_PLACES || !layout_get(place, &l)) {
        l.x = s->x; l.y = s->y; l.w = s->w; l.h = s->h;
        layout_scale(&l, sw, sh);
    }
    s->x = l.x; s->y = l.y; s->w = l.w; s->h = l.h;
}

static BOOL open_saved(SWin *s)
{
    static ZPrefs keep;
    BOOL ok;
    int i, k;
    if (!s->w || !s->pane[0].n)
        return FALSE;
    if (!s->pane[1].n)
        s->split = SPLIT_NONE;
    keep = zprefs;
    zprefs.x = s->x;
    zprefs.y = s->y;
    zprefs.w = s->w;
    zprefs.h = s->h;
    zprefs.split = s->split;
    for (i = 0; i < ZPANES; i++) {
        STab *t = &s->pane[i].t[0];
        if (!s->pane[i].n)
            continue;
        zprefs.view[i] = t->view;
        zprefs.sort[i] = t->sort;
        zprefs.rev[i] = t->rev;
        xstrlcpy(zprefs.path[i], t->path, sizeof(zprefs.path[i]));
    }
    gui_exact_box = TRUE;
    ok = gui_new_window(NULL, FALSE);
    gui_exact_box = FALSE;
    zprefs = keep;
    if (!ok)
        return FALSE;
    for (i = 0; i < ZPANES; i++) {
        SPane *sp = &s->pane[i];
        Pane *p = &zpane[i];
        /* each goes right after the first, so the last one first */
        for (k = sp->n - 1; k > 0; k--)
            if (tab_new(p, sp->t[k].path, FALSE)) {
                p->tab[1].view = sp->t[k].view;
                p->tab[1].sortby = sp->t[k].sort;
                p->tab[1].sortrev = sp->t[k].rev;
            }
        if (sp->cur > 0 && sp->cur < p->ntabs)
            tab_select(p, sp->cur);
    }
    if (s->active == 1 && s->split != SPLIT_NONE)
        gui_set_active(1);
    return TRUE;
}

/* open the windows of last time; how many */
int session_restore(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin = me->pr_WindowPtr;
    static char line[ZPATH_MAX + 64];
    SWin *s;
    BPTR fh;
    int n = 0, place = 0, sw = 0, sh = 0;

    if (!zprefs.session || !(s = AllocVec(sizeof(SWin), MEMF_ANY | MEMF_CLEAR)))
        return 0;
    if (!(fh = safe_read(S_FILE))) {
        FreeVec(s);
        return 0;
    }
    me->pr_WindowPtr = (APTR)-1;        /* a disk that is out: no requester */
    while (FGets(fh, (STRPTR)line, sizeof(line))) {
        char *nl = strchr(line, '\n'), *q = line;
        int v[6], i;
        BOOL win = !strncmp(line, "Window=", 7), tab = !strncmp(line, "Tab=", 4);
        if (nl) *nl = 0;
        if (!strncmp(line, "Screen=", 7) && (q = strchr(line, ','))) {
            sw = atoi(line + 7);
            sh = atoi(q + 1);
        }
        if (!win && !tab)
            continue;
        q = strchr(line, '=') + 1;
        memset(v, 0, sizeof(v));
        for (i = 0; i < (win ? 6 : 5) && q; i++) {
            v[i] = atoi(q);
            if ((q = strchr(q, ',')))
                q++;
        }
        if (win) {
            other_screen(s, place++, sw, sh);
            n += open_saved(s);
            memset(s, 0, sizeof(*s));
            s->x = v[0]; s->y = v[1]; s->w = v[2]; s->h = v[3];
            s->split = v[4] == SPLIT_VERT || v[4] == SPLIT_HORIZ ? v[4] : SPLIT_NONE;
            s->active = v[5];
        } else if (q && v[0] >= 0 && v[0] < ZPANES && s->pane[v[0]].n < ZTABS_MAX && there(q)) {
            SPane *sp = &s->pane[v[0]];
            STab *t = &sp->t[sp->n];
            if (v[1])
                sp->cur = sp->n;
            t->view = v[2] == VIEW_ICONS ? VIEW_ICONS : VIEW_LIST;
            t->sort = v[3];
            t->rev = v[4] != 0;
            xstrlcpy(t->path, q, sizeof(t->path));
            sp->n++;
        }
    }
    other_screen(s, place, sw, sh);
    n += open_saved(s);
    Close(fh);
    me->pr_WindowPtr = oldwin;
    FreeVec(s);
    emit(0, &saved);                    /* nothing to write until it changes */
    last = saved;
    return n;
}
