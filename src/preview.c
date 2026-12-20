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
#include "icons16.h"

#define TEXTMAX   6144
#define PICMAX    (16UL * 1024 * 1024)     /* do not try to show bigger files */

Object *zpreview;
BOOL    zpreview_on;

static struct Hook rhook;
static char   curpath[ZPATH_MAX];      /* what is shown */
static char   wantpath[ZPATH_MAX];     /* what should be shown */
static ULONG  due;                     /* tick when to load */
static ZEntry info;                    /* copy of the entry shown */
static char   iname[ZNAME_MAX], icomment[80], isize[24], idate[24];

static Object *dto;                    /* picture datatype object */
static struct BitMap *pbm;
static UWORD   pw, ph, ow, oh;         /* shown and original size */

static char   *text;                   /* text preview */
static LONG    textlen;
static BOOL    textok;

/* ------------------------------------------------------------------ */

static void drop_content(void)
{
    if (dto) {
        DisposeDTObject(dto);
        dto = NULL;
    }
    pbm = NULL;
    pw = ph = 0;
    if (text) {
        FreeVec(text);
        text = NULL;
    }
    textlen = 0;
    textok = FALSE;
}

static void load_picture(const char *path, WORD maxw, WORD maxh)
{
    struct BitMapHeader *bmh = NULL;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin = me->pr_WindowPtr;

    me->pr_WindowPtr = (APTR)-1;           /* no "insert volume" requesters */
    dto = NewDTObject((APTR)path,
                      DTA_GroupID, GID_PICTURE,
                      PDTA_Screen, (ULONG)zscr,
                      PDTA_Remap, TRUE,
                      PDTA_DestMode, PMODE_V43,
                      PDTA_UseFriendBitMap, TRUE,
                      PDTA_FreeSourceBitMap, TRUE,
                      TAG_DONE);
    me->pr_WindowPtr = oldwin;
    if (!dto)
        return;
    if (GetDTAttrs(dto, PDTA_BitMapHeader, (ULONG)&bmh, TAG_DONE) != 1 || !bmh ||
        !bmh->bmh_Width || !bmh->bmh_Height) {
        drop_content();
        return;
    }
    ow = bmh->bmh_Width;
    oh = bmh->bmh_Height;
    pw = ow;
    ph = oh;
    if (pw > maxw || ph > maxh) {
        /* keep the aspect ratio */
        if ((ULONG)ow * maxh > (ULONG)oh * maxw) {
            pw = maxw;
            ph = (ULONG)oh * maxw / ow;
        } else {
            ph = maxh;
            pw = (ULONG)ow * maxh / oh;
        }
        if (pw < 1) pw = 1;
        if (ph < 1) ph = 1;
        DoMethod(dto, PDTM_SCALE, (ULONG)pw, (ULONG)ph, 0UL);
    }
    if (!DoDTMethod(dto, NULL, NULL, DTM_PROCLAYOUT, NULL, TRUE) ||
        GetDTAttrs(dto, PDTA_DestBitMap, (ULONG)&pbm, TAG_DONE) != 1 || !pbm) {
        drop_content();
        return;
    }
    /* the class may have ignored the scale request */
    {
        struct BitMapHeader *b2 = NULL;
        if (GetDTAttrs(dto, PDTA_BitMapHeader, (ULONG)&b2, TAG_DONE) == 1 && b2 &&
            b2->bmh_Width && b2->bmh_Width < pw) {
            pw = b2->bmh_Width;
            ph = b2->bmh_Height;
        }
    }
    if (GetBitMapAttr(pbm, BMA_WIDTH) < pw) pw = GetBitMapAttr(pbm, BMA_WIDTH);
    if (GetBitMapAttr(pbm, BMA_HEIGHT) < ph) ph = GetBitMapAttr(pbm, BMA_HEIGHT);
}

static void load_text(const char *path)
{
    BPTR fh;
    LONG n, i, bad = 0;

    if (!(text = AllocVec(TEXTMAX + 1, MEMF_ANY)))
        return;
    if (!(fh = Open((STRPTR)path, MODE_OLDFILE)))
        return;
    n = Read(fh, text, TEXTMAX);
    Close(fh);
    if (n <= 0)
        return;
    for (i = 0; i < n; i++) {
        UBYTE c = text[i];
        if (c == 0 || (c < 32 && c != 9 && c != 10 && c != 13 && c != 27 && c != 12))
            bad++;
    }
    textlen = n;
    text[n] = 0;
    textok = bad * 20 < n;                    /* less than 5% control chars */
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
    struct TextExtent te;
    LONG fit;
    if (len <= 0 || w <= 0)
        return y + rp->TxHeight + 1;
    fit = TextFit(rp, (STRPTR)s, len, &te, NULL, 1, w, rp->TxHeight + 1);
    if (fit > 0) {
        Move(rp, x, y + rp->TxBaseline);
        Text(rp, (STRPTR)s, fit);
    }
    return y + rp->TxHeight + 1;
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

    if (!curpath[0]) {
        SetAPen(rp, pens[TEXTPEN]);
        line_text(rp, x, y, w, "No selection", 12);
        return;
    }

    /* header: big icon and name */
    icon_draw_scaled(rp, kind_icon(info.kind), x, y, 2);
    SetAPen(rp, pens[HIGHLIGHTTEXTPEN]);
    SetSoftStyle(rp, FSF_BOLD, FSF_BOLD);
    line_text(rp, x + 40, y + 2, w - 40, iname, strlen(iname));
    SetSoftStyle(rp, 0, FSF_BOLD);
    SetAPen(rp, pens[TEXTPEN]);
    snprintf(line, sizeof(line), "%s%s%s", kind_name(info.kind),
             info.dtype > 0 ? "" : ", ", info.dtype > 0 ? "" : isize);
    line_text(rp, x + 40, y + 4 + rp->TxHeight, w - 40, line, strlen(line));
    y += 40 > (rp->TxHeight + 1) * 2 + 6 ? 40 : (rp->TxHeight + 1) * 2 + 6;

    snprintf(line, sizeof(line), "Modified: %s", idate);
    y = line_text(rp, x, y, w, line, strlen(line));
    {
        char pb[10];
        fmt_prot(pb, info.prot);
        snprintf(line, sizeof(line), "Protection: %s", pb);
        y = line_text(rp, x, y, w, line, strlen(line));
    }
    if (icomment[0]) {
        snprintf(line, sizeof(line), "Comment: %s", icomment);
        y = line_text(rp, x, y, w, line, strlen(line));
    }
    if (pbm) {
        snprintf(line, sizeof(line), "Picture: %u x %u", ow, oh);
        y = line_text(rp, x, y, w, line, strlen(line));
    }
    y += 6;
    SetAPen(rp, pens[SHADOWPEN]);
    Move(rp, x, y); Draw(rp, x + w - 1, y);
    y += 6;

    if (pbm) {
        WORD dx = x + (w - pw) / 2;
        WORD dh = bottom - y;
        WORD hh = ph < dh ? ph : dh;
        if (hh > 0)
            BltBitMapRastPort(pbm, 0, 0, rp, dx < x ? x : dx, y, pw < w ? pw : w, hh, 0xC0);
    } else if (text && textok) {
        /* text, line by line, tabs as spaces */
        LONG i = 0;
        SetAPen(rp, pens[TEXTPEN]);
        while (i < textlen && y + rp->TxHeight < bottom) {
            LONG s = i, n = 0;
            while (i < textlen && text[i] != 10 && text[i] != 13 && n < (LONG)sizeof(line) - 8) {
                UBYTE c = text[i++];
                if (c == 9) { do line[n++] = ' '; while (n & 3); }
                else line[n++] = c < 32 ? '.' : c;
            }
            if (i < textlen && text[i] == 13) i++;
            if (i < textlen && text[i] == 10) i++;
            (void)s;
            y = line_text(rp, x, y, w, line, n);
        }
    } else if (info.dtype <= 0 && wantpath[0] && !strcmp(wantpath, curpath)) {
        SetAPen(rp, pens[TEXTPEN]);
        line_text(rp, x, y, w, "No preview available", 20);
    }
}

static ULONG render(struct Hook *h, Object *o, struct gpRender *gpr)
{
    struct IBox *box = NULL;
    if (gpr && gpr->gpr_RPort) {
        GetAttr(SPACE_AreaBox, o, (ULONG *)&box);
        if (box && box->Width > 0)
            draw(gpr->gpr_RPort, box);
    }
    return 0;
}

static void redraw(void)
{
    struct IBox *box = NULL;
    if (!zwin || !zpreview || !zpreview_on)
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
    return zpreview = SpaceObject,
        GA_ID, 200,
        SPACE_MinWidth, 120,
        SPACE_RenderHook, (ULONG)&rhook,
        SPACE_Transparent, TRUE,
    End;
}

void preview_free(void)
{
    drop_content();
    curpath[0] = wantpath[0] = 0;
}

/* load what is under the cursor of the active pane */
static void load(void)
{
    Pane *p = &zpane[zactive];
    ZEntry *e = pane_cursor(p);
    struct IBox *box = NULL;

    drop_content();
    curpath[0] = 0;
    if (!e)
        goto show;
    pane_entry_path(p, e, curpath, sizeof(curpath));
    info = *e;
    xstrlcpy(iname, e->name, sizeof(iname));
    xstrlcpy(icomment, e->comment ? (char *)e->comment : "", sizeof(icomment));
    xstrlcpy(isize, e->sizetxt, sizeof(isize));
    xstrlcpy(idate, e->datetxt, sizeof(idate));
    if (p->arc || p->rem)
        goto show;                      /* details only: no local file */
    if (!(e->flags & ZEF_SNIFFED) && e->kind == KIND_FILE) {
        char d[ZPATH_MAX];
        xstrlcpy(d, curpath, sizeof(d));
        if (path_parent(d))
            sniff_kind(&info, d);
    }

    GetAttr(SPACE_AreaBox, zpreview, (ULONG *)&box);
    if (e->dtype < 0 && box) {
        if (info.kind == KIND_IMAGE && e->size < PICMAX) {
            gui_busy(TRUE);
            load_picture(curpath, box->Width - 12, box->Height - 140 > 32 ? box->Height - 140 : 32);
            gui_busy(FALSE);
        }
        if (!pbm && info.kind != KIND_EXEC && info.kind != KIND_LIBRARY &&
            info.kind != KIND_ARCHIVE && info.kind != KIND_DISKIMAGE && info.kind != KIND_IMAGE)
            load_text(curpath);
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

    if (!zpreview_on || !zpreview)
        return;
    p = &zpane[zactive];
    e = pane_cursor(p);
    if (e)
        pane_entry_path(p, e, now, sizeof(now));
    else
        now[0] = 0;
    if (strcmp(now, wantpath)) {
        strcpy(wantpath, now);
        due = zticks + 3;
        return;
    }
    if (due && zticks >= due) {
        due = 0;
        if (strcmp(wantpath, curpath) || !wantpath[0])
            load();
    }
}

/* the panel was resized: pictures are scaled for the old size */
void preview_resized(void)
{
    if (zpreview_on && pbm) {
        curpath[0] = 0;
        due = zticks + 1;
    }
}

/* the file changed on disk */
void preview_invalidate(void)
{
    curpath[0] = 0;
    due = zticks + 1;
}
