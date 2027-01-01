/*
 * Zorro - where the windows were on a screen of this size. The box in
 * Zorro.prefs and those in Session are of the last screen; when Zorro starts
 * on one of another size, they come from here (ENVARC:Zorro/Layouts,
 * "WIDTHxHEIGHT/place=x,y,w,h,split,preview" in each line), and if it was
 * never used on such a screen, they are made as big as the screen allows.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "zorro.h"
#include "net.h"
#include "conn.h"

#define L_FILE "ENVARC:Zorro/Layouts"
#define L_MAX  8000                     /* about 200 lines: the oldest ones go */

static BOOL head(const char *line, int w, int h, int *place, ZLayout *l)
{
    int v[9], i;
    const char *s = line;
    static const char sep[] = "x/=,,,,,";
    memset(v, 0, sizeof(v));
    for (i = 0; i < 9; i++) {
        char *e;
        v[i] = strtol(s, &e, 10);
        if (e == s)
            return FALSE;
        if (i < 8 && *e != sep[i])
            return FALSE;
        s = e + 1;
    }
    if (v[0] != w || v[1] != h)
        return FALSE;
    *place = v[2];
    if (l) {
        l->x = v[3]; l->y = v[4]; l->w = v[5]; l->h = v[6];
        l->split = v[7]; l->preview = v[8] != 0;
    }
    return TRUE;
}

/* the window at that place, on a screen like this one */
BOOL layout_get(int place, ZLayout *l)
{
    char *t = conn_read(L_FILE, L_MAX), *s = t, *e;
    BOOL ok = FALSE;
    int k;
    for (; s && *s && !ok; s = e ? e + 1 : NULL) {
        if ((e = strchr(s, '\n'))) *e = 0;
        ok = head(s, zscr->Width, zscr->Height, &k, l) && k == place && l->w > 0 && l->h > 0;
    }
    FreeVec(t);
    return ok;
}

/* n windows from the place first on are like this now; the others of this
 * screen at first and behind it (up to last) are forgotten */
void layout_put(int first, int last, const ZLayout *l, int n)
{
    char *t, *o, *s, *e;
    LONG at;
    int i, k;
    if (!zscr)
        return;
    t = conn_read(L_FILE, L_MAX);
    if (!(o = AllocVec(L_MAX + 1, MEMF_ANY))) {
        FreeVec(t);
        return;
    }
    at = snprintf(o, L_MAX, "# Zorro: the windows on screens of each size\n");
    for (i = 0; i < n; i++)             /* the ones of this screen first */
        at += snprintf(o + at, L_MAX - at, "%dx%d/%d=%d,%d,%d,%d,%d,%d\n", zscr->Width, zscr->Height,
                       first + i, l[i].x, l[i].y, l[i].w, l[i].h, l[i].split, l[i].preview);
    for (s = t; s && *s; s = e ? e + 1 : NULL) {
        LONG len;
        if ((e = strchr(s, '\n'))) *e = 0;
        if (*s == '#' || !*s || (head(s, zscr->Width, zscr->Height, &k, NULL) && k >= first && k <= last))
            continue;
        len = strlen(s);
        if (at + len + 2 > L_MAX)
            break;
        memcpy(o + at, s, len);
        at += len;
        o[at++] = '\n';
    }
    o[at] = 0;
    FreeVec(t);
    t = conn_read(L_FILE, L_MAX);
    if (!t || strcmp(t, o)) {
        BPTR d = CreateDir((STRPTR)"ENVARC:Zorro");
        if (d) UnLock(d);
        safe_write(L_FILE, o, at);
    }
    FreeVec(t);
    FreeVec(o);
}

/* l is of a screen of sw x sh: as it would be on this one */
void layout_scale(ZLayout *l, int sw, int sh)
{
    LONG bar = zscr->BarHeight + 1;
    if (sw <= 0 || sh <= bar)
        return;
    l->x = (LONG)l->x * zscr->Width / sw;
    l->w = (LONG)l->w * zscr->Width / sw;
    l->y = bar + ((LONG)l->y - bar) * (zscr->Height - bar) / (sh - bar);
    l->h = (LONG)l->h * (zscr->Height - bar) / (sh - bar);
    if (l->y < bar) l->y = bar;
    if (l->x < 0) l->x = 0;
}

/* at the start: the settings are of a screen of another size */
void layout_start(void)
{
    ZLayout l;
    if (zprefs.w && zprefs.sw && (zprefs.sw != zscr->Width || zprefs.sh != zscr->Height)) {
        if (layout_get(0, &l)) {
            zprefs.split = l.split;
            zprefs.preview = l.preview;
        } else {
            l.x = zprefs.x; l.y = zprefs.y; l.w = zprefs.w; l.h = zprefs.h;
            layout_scale(&l, zprefs.sw, zprefs.sh);
        }
        zprefs.x = l.x; zprefs.y = l.y; zprefs.w = l.w; zprefs.h = l.h;
    }
    zprefs.sw = zscr->Width;
    zprefs.sh = zscr->Height;
}

/* the settings are being saved */
void layout_save(void)
{
    ZLayout l;
    if (!zscr || !zprefs.w)
        return;
    l.x = zprefs.x; l.y = zprefs.y; l.w = zprefs.w; l.h = zprefs.h;
    l.split = zprefs.split;
    l.preview = zprefs.preview;
    layout_put(0, 0, &l, 1);
}
