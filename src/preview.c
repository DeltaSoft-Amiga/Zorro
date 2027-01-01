/*
 * Zorro - the preview panel (Ctrl+P).
 *
 * Shows the entry under the cursor of the active pane:
 *   - a header: large icon, name, type, size, date, protection, comment
 *   - pictures: any format with a datatype, scaled to fit (PDTM_SCALE),
 *     remapped for the screen, so it works on RTG and on AGA/ECS
 *   - text: the first lines of the file
 * Loading starts 300 ms after the cursor stops moving.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <graphics/gfx.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>
#include <gadgets/space.h>
#include <reaction/reaction_macros.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/datatypes.h>
#include <proto/space.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "archive.h"
#include "guidetext.h"
#include "utext.h"
#include "icons16.h"

#define TEXTMAX   6144
#define PICMAX    (16UL * 1024 * 1024)     /* do not try to show bigger files */

static struct Hook rhook;

/* each window has its own panel */
struct PvState {
    char   curpath[ZPATH_MAX];      /* what is shown */
    char   wantpath[ZPATH_MAX];     /* what should be shown */
    ULONG  due;                     /* tick when to load */
    ZEntry info;                    /* copy of the entry shown */
    char   iname[ZNAME_MAX], icomment[80], isize[24], idate[24];
    Object *dto;                    /* picture datatype object */
    struct BitMap *pbm;
    UWORD  pw, ph, ow, oh;          /* shown and original size */
    char  *text;                    /* text preview */
    LONG   textlen;
    BOOL   textok;
    BOOL   wrap;                    /* its lines are paragraphs (AmigaGuide) */
};
#define PV ((struct PvState *)zcur->pv)

/* ------------------------------------------------------------------ */

static void drop_content(void)
{
    if (PV->dto) {
        DisposeDTObject(PV->dto);
        PV->dto = NULL;
    }
    PV->pbm = NULL;
    PV->pw = PV->ph = 0;
    if (PV->text) {
        FreeVec(PV->text);
        PV->text = NULL;
    }
    PV->textlen = 0;
    PV->textok = FALSE;
    PV->wrap = FALSE;
}

/* is there a picture DataType for this file? (without decoding it) */
BOOL zpicture_ok(const char *path)
{
    BPTR lock = Lock((STRPTR)path, SHARED_LOCK);
    struct DataType *dt;
    BOOL ok = FALSE;
    if (!lock)
        return FALSE;
    if ((dt = ObtainDataType(DTST_FILE, (APTR)lock, TAG_DONE))) {
        ok = dt->dtn_Header->dth_GroupID == GID_PICTURE;
        ReleaseDataType(dt);
    }
    UnLock(lock);
    return ok;
}

static void load_picture(const char *path, WORD maxw, WORD maxh)
{
    struct BitMapHeader *bmh = NULL;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin = me->pr_WindowPtr;

    me->pr_WindowPtr = (APTR)-1;           /* no "insert volume" requesters */
    PV->dto = NewDTObject((APTR)path,
                      DTA_GroupID, GID_PICTURE,
                      PDTA_Screen, (ULONG)zscr,
                      PDTA_Remap, TRUE,
                      PDTA_DestMode, PMODE_V43,
                      PDTA_UseFriendBitMap, TRUE,
                      PDTA_FreeSourceBitMap, TRUE,
                      TAG_DONE);
    me->pr_WindowPtr = oldwin;
    if (!PV->dto)
        return;
    if (GetDTAttrs(PV->dto, PDTA_BitMapHeader, (ULONG)&bmh, TAG_DONE) != 1 || !bmh ||
        !bmh->bmh_Width || !bmh->bmh_Height) {
        drop_content();
        return;
    }
    PV->ow = bmh->bmh_Width;
    PV->oh = bmh->bmh_Height;
    PV->pw = PV->ow;
    PV->ph = PV->oh;
    if (PV->pw > maxw || PV->ph > maxh) {
        /* keep the aspect ratio */
        if ((ULONG)PV->ow * maxh > (ULONG)PV->oh * maxw) {
            PV->pw = maxw;
            PV->ph = (ULONG)PV->oh * maxw / PV->ow;
        } else {
            PV->ph = maxh;
            PV->pw = (ULONG)PV->ow * maxh / PV->oh;
        }
        if (PV->pw < 1) PV->pw = 1;
        if (PV->ph < 1) PV->ph = 1;
        DoMethod(PV->dto, PDTM_SCALE, (ULONG)PV->pw, (ULONG)PV->ph, 0UL);
    }
    if (!DoDTMethod(PV->dto, NULL, NULL, DTM_PROCLAYOUT, NULL, TRUE) ||
        GetDTAttrs(PV->dto, PDTA_DestBitMap, (ULONG)&PV->pbm, TAG_DONE) != 1 || !PV->pbm) {
        drop_content();
        return;
    }
    /* the class may have ignored the scale request */
    {
        struct BitMapHeader *b2 = NULL;
        if (GetDTAttrs(PV->dto, PDTA_BitMapHeader, (ULONG)&b2, TAG_DONE) == 1 && b2 &&
            b2->bmh_Width && b2->bmh_Width < PV->pw) {
            PV->pw = b2->bmh_Width;
            PV->ph = b2->bmh_Height;
        }
    }
    if (GetBitMapAttr(PV->pbm, BMA_WIDTH) < PV->pw) PV->pw = GetBitMapAttr(PV->pbm, BMA_WIDTH);
    if (GetBitMapAttr(PV->pbm, BMA_HEIGHT) < PV->ph) PV->ph = GetBitMapAttr(PV->pbm, BMA_HEIGHT);
}

#define GUIDEMAX 24576          /* of an AmigaGuide file: a long first page, its links take much room */

static void load_text(const char *path)
{
    BPTR fh;
    LONG n, i, bad = 0;
    char *g;

    if (!(PV->text = AllocVec(TEXTMAX + 1, MEMF_ANY)))
        return;
    if (!(fh = Open((STRPTR)path, MODE_OLDFILE)))
        return;
    n = Read(fh, PV->text, TEXTMAX);
    Close(fh);
    if (n <= 0)
        return;
    for (i = 0; i < n; i++) {
        UBYTE c = PV->text[i];
        if (c == 0 || (c < 32 && c != 9 && c != 10 && c != 13 && c != 27 && c != 12))
            bad++;
    }
    if (guide_is(PV->text, n) && (g = AllocVec(GUIDEMAX, MEMF_ANY))) {
        /* its pages, without the commands */
        if ((fh = Open((STRPTR)path, MODE_OLDFILE))) {
            LONG m = Read(fh, g, GUIDEMAX);
            Close(fh);
            if (m > 0)
                n = guide_text(g, m, PV->text, TEXTMAX);
            PV->wrap = TRUE;
        }
        FreeVec(g);
    }
    PV->textlen = n;
    PV->text[n] = 0;
    PV->textok = bad * 20 < n;                    /* less than 5% control chars */
}

static void load_archive(const char *path, ULONG size)
{
    if ((PV->text = AllocVec(TEXTMAX + 1, MEMF_ANY)) && arc_details(path, size, PV->text, TEXTMAX)) {
        PV->textlen = strlen(PV->text);
        PV->textok = TRUE;
    }
}

static void fmt_prot(char *buf, ULONG prot)
{
    /* hsparwed; r,w,e,d bits are active low */
    static const char flags[] = "hsparwed";
    int i;
    for (i = 0; i < 8; i++) {
        BOOL set = (prot & (1 << (7 - i))) != 0;
        if (i >= 4) set = !set;
        buf[i] = set ? flags[i] : '-';
    }
    buf[8] = 0;
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

static WORD line_text(struct RastPort *rp, WORD x, WORD y, WORD w, const char *s, LONG len)
{
    LONG fit;
    if (len <= 0 || w <= 0)
        return y + rp->TxHeight + 1;
    fit = ut_fit(rp, s, len, w);
    if (fit > 0) {
        Move(rp, x, y + rp->TxBaseline);
        ut_text(rp, s, fit);
    }
    return y + rp->TxHeight + 1 + (ut_wide(s, len) ? UT_DOWN(rp->TxHeight) : 0);
}

static void draw(struct RastPort *rp, struct IBox *b)
{
    UWORD *pens = zdri->dri_Pens;
    WORD x = b->Left + 6, y = b->Top + 6, w = b->Width - 12;
    WORD bottom = b->Top + b->Height - 4;
    char line[ZPATH_MAX];

    SetAPen(rp, pens[BACKGROUNDPEN]);
    RectFill(rp, b->Left, b->Top, b->Left + b->Width - 1, b->Top + b->Height - 1);
    if (b->Width < 40 || b->Height < 40)
        return;
    SetDrMd(rp, JAM1);
    if (zdri->dri_Font)
        SetFont(rp, zdri->dri_Font);

    if (!PV->curpath[0]) {
        SetAPen(rp, pens[TEXTPEN]);
        line_text(rp, x, y, w, "No selection", 12);
        return;
    }

    /* header: big icon and name */
    icon_draw_scaled(rp, kind_icon(PV->info.kind), x, y, 2);
    SetAPen(rp, pens[HIGHLIGHTTEXTPEN]);
    SetSoftStyle(rp, FSF_BOLD, FSF_BOLD);
    line_text(rp, x + 40, y + 2, w - 40, PV->iname, strlen(PV->iname));
    SetSoftStyle(rp, 0, FSF_BOLD);
    SetAPen(rp, pens[TEXTPEN]);
    snprintf(line, sizeof(line), "%s%s%s", kind_name(PV->info.kind),
             PV->info.dtype > 0 ? "" : ", ", PV->info.dtype > 0 ? "" : PV->isize);
    line_text(rp, x + 40, y + 4 + rp->TxHeight, w - 40, line, strlen(line));
    y += 40 > (rp->TxHeight + 1) * 2 + 6 ? 40 : (rp->TxHeight + 1) * 2 + 6;

    snprintf(line, sizeof(line), "Modified: %s", PV->idate);
    y = line_text(rp, x, y, w, line, strlen(line));
    {
        char pb[10];
        fmt_prot(pb, PV->info.prot);
        snprintf(line, sizeof(line), "Protection: %s", pb);
        y = line_text(rp, x, y, w, line, strlen(line));
    }
    if (PV->icomment[0]) {
        snprintf(line, sizeof(line), "Comment: %s", PV->icomment);
        y = line_text(rp, x, y, w, line, strlen(line));
    }
    if (PV->pbm) {
        snprintf(line, sizeof(line), "Picture: %u x %u", PV->ow, PV->oh);
        y = line_text(rp, x, y, w, line, strlen(line));
    }
    y += 6;
    SetAPen(rp, pens[SHADOWPEN]);
    Move(rp, x, y); Draw(rp, x + w - 1, y);
    y += 6;

    if (PV->pbm) {
        WORD dx = x + (w - PV->pw) / 2;
        WORD dh = bottom - y;
        WORD hh = PV->ph < dh ? PV->ph : dh;
        if (hh > 0)
            BltBitMapRastPort(PV->pbm, 0, 0, rp, dx < x ? x : dx, y, PV->pw < w ? PV->pw : w, hh, 0xC0);
    } else if (PV->text && PV->textok) {
        /* PV->text, line by line, tabs as spaces */
        LONG i = 0;
        SetAPen(rp, pens[TEXTPEN]);
        while (i < PV->textlen && y + rp->TxHeight < bottom) {
            LONG s = i, n = 0;
            while (i < PV->textlen && PV->text[i] != 10 && PV->text[i] != 13 && n < (LONG)sizeof(line) - 8) {
                UBYTE c = PV->text[i++];
                if (c == 9) { do line[n++] = ' '; while (n & 3); }
                else line[n++] = c < 32 ? '.' : c;
            }
            if (i < PV->textlen && PV->text[i] == 13) i++;
            if (i < PV->textlen && PV->text[i] == 10) i++;
            (void)s;
            if (PV->wrap && n && ut_fit(rp, line, n, w) < n) {
                /* (one that is moved to the middle with spaces: without them) */
                const char *q = line;
                while (n && *q == ' ') q++, n--;
                while (n && y + rp->TxHeight < bottom) {
                    LONG f = ut_fit(rp, q, n, w), k = f;
                    if (f < n) {
                        while (k > 0 && q[k] != ' ') k--;
                        if (k <= 0) k = f > 0 ? f : 1;
                    }
                    y = line_text(rp, x, y, w, q, k);
                    q += k;
                    n -= k;
                    while (n && *q == ' ') q++, n--;
                }
            } else
                y = line_text(rp, x, y, w, line, n);
        }
    } else if (PV->info.dtype <= 0 && PV->wantpath[0] && !strcmp(PV->wantpath, PV->curpath)) {
        SetAPen(rp, pens[TEXTPEN]);
        line_text(rp, x, y, w, "No preview available", 20);
    }
}

static ULONG render(struct Hook *h, Object *o, struct gpRender *gpr)
{
    struct IBox *box = NULL;
    ZWinCtx *cur = zcur, *c;
    /* the panel of the window it is in, which may not be the current one */
    FOR_WINDOWS(c)
        if (c->preview == o)
            zcur = c;
    if (gpr && gpr->gpr_RPort && zcur->pv) {
        GetAttr(SPACE_AreaBox, o, (ULONG *)&box);
        if (box && box->Width > 0)
            draw(gpr->gpr_RPort, box);
    }
    zcur = cur;
    return 0;
}

static void redraw(void)
{
    struct IBox *box = NULL;
    if (!zwin || !zpreview || !zpreview_on || !zcur->pv)
        return;
    GetAttr(SPACE_AreaBox, zpreview, (ULONG *)&box);
    if (box && box->Width > 0)
        draw(zwin->RPort, box);
}

/* ------------------------------------------------------------------ */

Object *preview_create(void)
{
    rhook.h_Entry = (APTR)HookEntry;
    rhook.h_SubEntry = (APTR)render;
    if (!zcur->pv && !(zcur->pv = AllocVec(sizeof(struct PvState), MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    return zpreview = SpaceObject,
        GA_ID, 200,
        SPACE_MinWidth, 120,
        SPACE_RenderHook, (ULONG)&rhook,
        SPACE_Transparent, TRUE,
    End;
}

/* the current window's panel */
void preview_free(void)
{
    if (!zcur->pv)
        return;
    drop_content();
    FreeVec(zcur->pv);
    zcur->pv = NULL;
}

/* load what is under the cursor of the active pane */
static void load(void)
{
    Pane *p = &zpane[zactive];
    ZEntry *e = pane_cursor(p);
    struct IBox *box = NULL;

    drop_content();
    PV->curpath[0] = 0;
    if (!e)
        goto show;
    pane_entry_path(p, e, PV->curpath, sizeof(PV->curpath));
    PV->info = *e;
    xstrlcpy(PV->iname, e->name, sizeof(PV->iname));
    xstrlcpy(PV->icomment, e->comment ? (char *)e->comment : "", sizeof(PV->icomment));
    xstrlcpy(PV->isize, e->sizetxt, sizeof(PV->isize));
    xstrlcpy(PV->idate, e->datetxt, sizeof(PV->idate));
    if (p->arc || p->rem || search_foreign(p))
        goto show;                      /* details only: no local file */
    if (!(e->flags & ZEF_SNIFFED) && e->kind == KIND_FILE) {
        char d[ZPATH_MAX];
        xstrlcpy(d, PV->curpath, sizeof(d));
        if (path_parent(d))
            sniff_kind(&PV->info, d);
    }

    GetAttr(SPACE_AreaBox, zpreview, (ULONG *)&box);
    if (e->dtype < 0 && box) {
        if (PV->info.kind == KIND_IMAGE && e->size < PICMAX) {
            gui_busy(TRUE);
            load_picture(PV->curpath, box->Width - 12, box->Height - 140 > 32 ? box->Height - 140 : 32);
            gui_busy(FALSE);
        }
        if (!PV->pbm && PV->info.kind != KIND_EXEC && PV->info.kind != KIND_LIBRARY &&
            PV->info.kind != KIND_ARCHIVE && PV->info.kind != KIND_DISKIMAGE && PV->info.kind != KIND_IMAGE)
            load_text(PV->curpath);
        if (PV->info.kind == KIND_ARCHIVE || PV->info.kind == KIND_DISKIMAGE) {
            gui_busy(TRUE);
            load_archive(PV->curpath, e->size);
            gui_busy(FALSE);
        }
    }
show:
    redraw();
}

/* called every tick: notice cursor changes, load after a short pause */
void preview_tick(void)
{
    Pane *p;
    ZEntry *e;
    char now[ZPATH_MAX];

    if (!zpreview_on || !zpreview || !zcur->pv)
        return;
    p = &zpane[zactive];
    e = pane_cursor(p);
    if (e)
        pane_entry_path(p, e, now, sizeof(now));
    else
        now[0] = 0;
    if (strcmp(now, PV->wantpath)) {
        strcpy(PV->wantpath, now);
        PV->due = zticks + 3;
        return;
    }
    if (PV->due && zticks >= PV->due) {
        PV->due = 0;
        if (strcmp(PV->wantpath, PV->curpath) || !PV->wantpath[0])
            load();
    }
}

/* the panel was resized: pictures are scaled for the old size */
void preview_resized(void)
{
    if (!zcur->pv)
        return;
    if (zpreview_on && PV->pbm) {
        PV->curpath[0] = 0;
        PV->due = zticks + 1;
    }
}

/* the file changed on disk */
void preview_invalidate(void)
{
    if (!zcur->pv)
        return;
    PV->curpath[0] = 0;
    PV->due = zticks + 1;
}
