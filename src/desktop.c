/*
 * Zorro - desktop mode
 *
 * A borderless backdrop window on the Workbench screen, in front of
 * Workbench's own backdrop, that shows what Workbench shows there: the
 * mounted volumes and the icons left out on them (desktop:// in virt.c),
 * at the positions saved in their icons, over the Workbench wallpaper
 * (ENV:Sys/WBPattern.prefs) with the icon text font and pens from
 * ENV:Sys/Font.prefs.
 *
 * Workbench keeps running underneath, so AppIcons in its own window,
 * WBStartup, OpenWorkbenchObject() and programs started from icons work
 * as before. Drawers and volumes open in Zorro's file manager window.
 *
 *   click, Shift+click, lasso      select
 *   drag                           move (Snapshot keeps the place)
 *   double-click, Enter            open
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <graphics/regions.h>
#include <libraries/gadtools.h>
#include <datatypes/datatypes.h>
#include <datatypes/pictureclass.h>
#include <prefs/prefhdr.h>
#include <prefs/wbpattern.h>
#include <prefs/font.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <devices/inputevent.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/gadtools.h>
#include "visinfo.h"
#include <proto/datatypes.h>
#include <proto/diskfont.h>
#include <proto/icon.h>
#include <proto/wb.h>
#include <proto/utility.h>
#include <proto/rexxsyslib.h>
#include <rexx/storage.h>
#include <rexx/rxslib.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include <intuition/intuitionbase.h>
#include <dos/dostags.h>
#include "zorro.h"
#include "utext.h"
#include "ctxmenu.h"
#include "desktop.h"
#include "cmd.h"
#include "wbpatch.h"
#include "fileops.h"

#define MAX_DICONS    256
#define DRAG_START    4          /* pixels the mouse moves before a drag */
#define GRID_W        90         /* auto placement cell */
#define GRID_H        52         /* + the font height */

typedef struct DIcon {
    char   path[ZPATH_MAX];     /* "Work:" or "SYS:Utilities/Clock" */
    char   label[ZNAME_MAX];
    struct DiskObject *dob;
    struct DiskObject *tdob;    /* the icon theme's image, drawn instead (not ours) */
    BOOL   owndob;              /* dob is the object's own .info (we free it) */
    WORD   x, y;                /* image top-left, window coordinates */
    WORD   ox, oy;              /* where a drag took it from */
    WORD   iw, ih;              /* image size */
    WORD   lw;                  /* label width */
    UBYTE  kind;
    BOOL   sel, vol, placed, seen;
    BOOL   hasxy;               /* x,y are a place to keep */
    ULONG  app;                 /* AppIcon: its wbpatch serial, else 0 */
} DIcon;

struct Window *zdesk;
static struct Menu *dmenus;
static BOOL dmenus_stale;       /* to be made again, see build_menus */
static ULONG dmenus_gen;        /* counts the strips made */
static APTR dvi;
static DIcon *ic;
static LONG nic;
static struct TextFont *dfont;
static UBYTE fpen = 1, bpen = 0, fmode = JAM1;
static WORD fonth = 8;

/* wallpaper */
static Object *wpobj;
static struct BitMap *wpbm;
static WORD wpw, wph;
static UWORD wpplace;
static UWORD *wppat;            /* chip RAM pattern, 16 rows x depth */
static BYTE wpdepth;

/* mouse state */
static BOOL lmb, dragging, lasso;
static WORD mx0, my0, mx1, my1;    /* press point, last point */
static LONG presshit = -1;
static ULONG lsecs, lmics;
static LONG lclick = -1;

static LONG selected_paths(const char **v, LONG max, BOOL novol);
static void draw_outlines(WORD dx, WORD dy);

/* ------------------------------------------------------------------ */
/* menus                                                               */

enum {
    DM_NONE, DM_OPEN, DM_INFO, DM_SNAPSHOT, DM_SNAPALL, DM_CLEANUP,
    DM_PUTAWAY, DM_SELALL, DM_BROWSER, DM_EXECUTE, DM_REDRAW, DM_UPDATE,
    DM_ABOUT, DM_QUIT, DM_FORMAT, DM_EMPTYTRASH, DM_SHELL,
    DM_WALLPAPER, DM_SETWALL,
    DM_BYNAME, DM_BYTYPE, DM_BYDATE, DM_BYSIZE,     /* Clean Up By */
    DM_NETWORK, DM_NEWVERSION, DM_EDITPROGRAMS, DM_WEB, DM_UNDO, DM_DISKTOOL, DM_HISTORY, DM_SCREENSHOT, DM_KEYBOARD, DM_REPORT, DM_OPS, DM_METER, DM_AMIPART, DM_IGAME,
    DM_APPBASE = 1000,          /* + index in toolserial[]: a Tools menu item */
    DM_PROGBASE = 2000          /* + line of the Programs menu (programs.c) */
};

#define MAX_TOOLS 48
static ULONG toolserial[MAX_TOOLS];
static struct NewMenu *dynmenu;  /* and after its lines, their texts */

static struct NewMenu dnewmenu[] = {
    { NM_TITLE, (STRPTR)"Desktop",              0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"File Manager",         (STRPTR)"N", 0, 0, (APTR)DM_BROWSER },
    {  NM_ITEM, (STRPTR)"Execute Command...",   (STRPTR)"E", 0, 0, (APTR)DM_EXECUTE },
    {  NM_ITEM, (STRPTR)"Undo",                 (STRPTR)"Z", 0, 0, (APTR)DM_UNDO },
    {  NM_ITEM, (STRPTR)"File Operations...",   0, 0, 0, (APTR)DM_OPS },
    {  NM_ITEM, NM_BARLABEL,                    0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Redraw All",           0, 0, 0, (APTR)DM_REDRAW },
    {  NM_ITEM, (STRPTR)"Update All",           0, 0, 0, (APTR)DM_UPDATE },
    {  NM_ITEM, NM_BARLABEL,                    0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Change Wallpaper...",  0, 0, 0, (APTR)DM_WALLPAPER },
    {  NM_ITEM, (STRPTR)"Edit Programs Menu...", 0, 0, 0, (APTR)DM_EDITPROGRAMS },
    {  NM_ITEM, NM_BARLABEL,                    0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"About Zorro...",       0, 0, 0, (APTR)DM_ABOUT },
    {  NM_ITEM, (STRPTR)"Quit Desktop...",      (STRPTR)"Q", 0, 0, (APTR)DM_QUIT },
    { NM_TITLE, (STRPTR)"Window",               0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Select Contents",      (STRPTR)"A", 0, 0, (APTR)DM_SELALL },
    {  NM_ITEM, (STRPTR)"Clean Up",             (STRPTR)".", 0, 0, (APTR)DM_CLEANUP },
    {  NM_ITEM, (STRPTR)"Clean Up By",          0, 0, 0, 0 },
    {   NM_SUB, (STRPTR)"Name",                 0, 0, 0, (APTR)DM_BYNAME },
    {   NM_SUB, (STRPTR)"Type",                 0, 0, 0, (APTR)DM_BYTYPE },
    {   NM_SUB, (STRPTR)"Date",                 0, 0, 0, (APTR)DM_BYDATE },
    {   NM_SUB, (STRPTR)"Size",                 0, 0, 0, (APTR)DM_BYSIZE },
    {  NM_ITEM, (STRPTR)"Snapshot All",         0, 0, 0, (APTR)DM_SNAPALL },
    { NM_TITLE, (STRPTR)"Icons",                0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Open",                 (STRPTR)"O", 0, 0, (APTR)DM_OPEN },
    {  NM_ITEM, (STRPTR)"Information...",       (STRPTR)"I", 0, 0, (APTR)DM_INFO },
    {  NM_ITEM, (STRPTR)"Snapshot",             (STRPTR)"S", 0, 0, (APTR)DM_SNAPSHOT },
    {  NM_ITEM, (STRPTR)"Put Away",             (STRPTR)"P", 0, 0, (APTR)DM_PUTAWAY },
    {  NM_ITEM, NM_BARLABEL,                    0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Format Disk...",       0, 0, 0, (APTR)DM_FORMAT },
    {  NM_ITEM, (STRPTR)"Empty Trash",          0, 0, 0, (APTR)DM_EMPTYTRASH },
    {  NM_END,  0, 0, 0, 0, 0 }
};
#define N_DNEWMENU (sizeof(dnewmenu) / sizeof(dnewmenu[0]) - 1)

/* the Tools menu: what the installer puts in (a ghosted one is not here), and below
 * them the programs' AppMenuItems */
static const struct NewMenu toolmenu[] = {
    { NM_TITLE, (STRPTR)"Tools",             0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Disk Space, ADF, Duplicates...", 0, 0, 0, (APTR)DM_DISKTOOL },
    {  NM_ITEM, (STRPTR)"Clipboard History...", 0, 0, 0, (APTR)DM_HISTORY },
    {  NM_ITEM, (STRPTR)"Screenshot...", 0, 0, 0, (APTR)DM_SCREENSHOT },
    {  NM_ITEM, (STRPTR)"Keyboard Languages...", 0, 0, 0, (APTR)DM_KEYBOARD },
    {  NM_ITEM, (STRPTR)"System Meter", 0, 0, 0, (APTR)DM_METER },
    {  NM_ITEM, (STRPTR)"Network...", 0, 0, 0, (APTR)DM_NETWORK },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Web Browser", (STRPTR)"B", 0, 0, (APTR)DM_WEB },
    {  NM_ITEM, (STRPTR)"AmiPart, Hard Disks...", 0, 0, 0, (APTR)DM_AMIPART },
    {  NM_ITEM, (STRPTR)"iGame, WHDLoad Games...", 0, 0, 0, (APTR)DM_IGAME },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"System Report...", 0, 0, 0, (APTR)DM_REPORT },
    {  NM_ITEM, (STRPTR)"Check for New Version...", 0, 0, 0, (APTR)DM_NEWVERSION },
};
#define N_TOOLMENU ((LONG)(sizeof(toolmenu) / sizeof(toolmenu[0])))

/* the same items of the file manager's menu: deps.c knows their programs */
static ULONG tool_cmd(ULONG dm)
{
    switch (dm) {
    case DM_DISKTOOL:   return CMD_DISKTOOL;
    case DM_HISTORY:    return CMD_HISTORY;
    case DM_SCREENSHOT: return CMD_SCREENSHOT;
    case DM_KEYBOARD:   return CMD_KEYBOARD;
    case DM_METER:      return CMD_METER;
    case DM_NETWORK:    return CMD_NETWORK;
    case DM_WEB:        return CMD_WEBBROWSER;
    case DM_AMIPART:    return CMD_AMIPART;
    case DM_IGAME:      return CMD_IGAME;
    case DM_REPORT:     return CMD_REPORT;
    case DM_NEWVERSION: return CMD_NEWVERSION;
    }
    return CMD_NONE;
}

void desktop_menus_stale(void)
{
    dmenus_stale = TRUE;                /* desktop_tick */
}

/* the menu keeps pointing at its texts, and the program that added a line
 * may remove it while the menu is open: a copy */
static STRPTR menu_text(char **at, const char *s, ULONG len)
{
    char *t = *at;
    xstrlcpy(t, s, len);
    *at += strlen(t) + 1;
    return (STRPTR)t;
}

static void build_menus(void)
{
    struct NewMenu *nm;
    char *txt, *end;
    LONG lines = N_DNEWMENU + N_TOOLMENU + 3, bytes = 0;
    LONG n = N_DNEWMENU, nt = 0, i;
    ZApp *a;

    dmenus_stale = FALSE;
    if (zdesk && dmenus) {
        ClearMenuStrip(zdesk);          /* waits while the menu is open */
        if (menus_picked(zdesk)) {
            /* what was just picked is in this strip: later (desktop_tick) */
            ResetMenuStrip(zdesk, dmenus);
            dmenus_stale = TRUE;
            return;
        }
    }
    if (dmenus) FreeMenus(dmenus);
    dmenus = NULL;
    dmenus_gen++;
    if (dynmenu) FreeVec(dynmenu);
    lines += programs_load() + 1;
    wbp_lock();
    for (a = wbp_first(); a; a = wbp_next(a))
        if (a->type == ZAPP_MENU) {
            lines += 1;
            bytes += strlen(a->text) + strlen(a->key) + 2;
        }
    if (!(dynmenu = AllocVec(sizeof(struct NewMenu) * lines + bytes + 80, MEMF_CLEAR))) {
        wbp_unlock();
        return;
    }
    nm = dynmenu;
    txt = (char *)(nm + lines);
    end = txt + bytes;
    CopyMem(dnewmenu, nm, sizeof(struct NewMenu) * N_DNEWMENU);
    n += programs_menu(nm + n, DM_PROGBASE);
    CopyMem((APTR)toolmenu, nm + n, sizeof(toolmenu));
    for (i = 0; i < N_TOOLMENU; i++)
        if (nm[n + i].nm_UserData && tool_missing(tool_cmd((ULONG)nm[n + i].nm_UserData)))
            nm[n + i].nm_Flags |= NM_ITEMDISABLED;
    n += N_TOOLMENU;
    for (a = wbp_first(); a; a = wbp_next(a)) {
        ZApp *b;
        if (a->type != ZAPP_MENU || a->usekey || nt >= MAX_TOOLS || n >= lines - 1 || txt > end)
            continue;
        if (!nt) {
            nm[n].nm_Type = NM_ITEM;
            nm[n++].nm_Label = NM_BARLABEL;
        }
        nm[n].nm_Type = NM_ITEM;
        if (!strcmp(a->text, "~")) {        /* ToolsMenu's separator */
            nm[n++].nm_Label = NM_BARLABEL;
            continue;
        }
        nm[n].nm_Label = menu_text(&txt, a->text, sizeof(a->text));
        nm[n].nm_CommKey = a->key[0] ? menu_text(&txt, a->key, sizeof(a->key)) : NULL;
        if (a->getkey) {
            nm[n++].nm_UserData = (APTR)DM_NONE;     /* a sub-menu title */
            for (b = wbp_first(); b && nt < MAX_TOOLS && n < lines - 1 && txt <= end; b = wbp_next(b))
                if (b->type == ZAPP_MENU && b->usekey == a->getkey) {
                    nm[n].nm_Type = NM_SUB;
                    nm[n].nm_Label = menu_text(&txt, b->text, sizeof(b->text));
                    nm[n].nm_CommKey = b->key[0] ? menu_text(&txt, b->key, sizeof(b->key)) : NULL;
                    toolserial[nt] = b->serial;
                    nm[n++].nm_UserData = (APTR)(DM_APPBASE + nt++);
                }
            continue;
        }
        toolserial[nt] = a->serial;
        nm[n++].nm_UserData = (APTR)(DM_APPBASE + nt++);
    }
    nm[n].nm_Type = NM_END;
    if ((dmenus = CreateMenus(nm, GTMN_FrontPen, 0, TAG_DONE)) &&
        LayoutMenus(dmenus, dvi, GTMN_NewLookMenus, TRUE, TAG_DONE) && zdesk) {
        menus_init(dmenus);
        SetMenuStrip(zdesk, dmenus);
    }
    wbp_unlock();
}

/* ------------------------------------------------------------------ */
/* preferences: wallpaper and icon text                                */

/* the chunks of an IFF PREF file, one by one */
static LONG read_file(const char *name, UBYTE **out)
{
    BPTR fh = Open((STRPTR)name, MODE_OLDFILE);
    LONG len;
    UBYTE *buf;
    *out = NULL;
    if (!fh)
        return 0;
    Seek(fh, 0, OFFSET_END);
    len = Seek(fh, 0, OFFSET_BEGINNING);
    if (len <= 12 || len > 65536 || !(buf = AllocVec(len, MEMF_ANY))) {
        Close(fh);
        return 0;
    }
    if (Read(fh, buf, len) != len) {
        FreeVec(buf);
        len = 0;
        buf = NULL;
    }
    Close(fh);
    *out = buf;
    return len;
}

static UBYTE *next_chunk(UBYTE *buf, LONG len, LONG *pos, ULONG id, ULONG *clen)
{
    while (*pos >= 0 && *pos + 8 <= len) {
        ULONG cid = *(ULONG *)(buf + *pos), l = *(ULONG *)(buf + *pos + 4);
        UBYTE *data = buf + *pos + 8;
        if (l > (ULONG)(len - *pos - 8))
            break;                      /* cut off, or damaged */
        *pos += 8 + ((l + 1) & ~1UL);
        if (cid == id) {
            *clen = l;
            return data;
        }
    }
    return NULL;
}

#ifndef ID_PTRN
#define ID_PTRN MAKE_ID('P', 'T', 'R', 'N')
#endif
#ifndef ID_FONT
#define ID_FONT MAKE_ID('F', 'O', 'N', 'T')
#endif

/* A picture takes seconds to load on a slow Amiga: a process of its own does
 * it, and the desktop can be used meanwhile (desktop_tick shows it) */
static struct {
    char  name[256];
    UWORD place, sw, sh, w, h;
    BOOL  remap;
    Object *obj;
    struct BitMap *bm;
} wpj;
static struct Process *volatile wpproc;
static volatile BOOL wpdone;

static void wp_read(void)
{
    struct BitMapHeader *bmh = NULL;
    Object *o = NewDTObject((APTR)wpj.name,
                            DTA_GroupID, GID_PICTURE,
                            PDTA_Screen, (ULONG)zscr,
                            PDTA_Remap, wpj.remap,
                            PDTA_DestMode, PMODE_V43,
                            PDTA_UseFriendBitMap, TRUE,
                            PDTA_FreeSourceBitMap, TRUE,
                            TAG_DONE);
    wpj.obj = NULL;
    wpj.bm = NULL;
    if (!o)
        return;
    if (wpj.place == WBPF_PLACEMENT_SCALE || wpj.place == WBPF_PLACEMENT_SCALEGOOD)
        DoMethod(o, PDTM_SCALE, (ULONG)wpj.sw, (ULONG)wpj.sh, 0UL);
    if (DoDTMethod(o, NULL, NULL, DTM_PROCLAYOUT, NULL, TRUE) &&
        GetDTAttrs(o, PDTA_DestBitMap, (ULONG)&wpj.bm, PDTA_BitMapHeader, (ULONG)&bmh,
                   TAG_DONE) == 2 && wpj.bm && bmh) {
        wpj.w = GetBitMapAttr(wpj.bm, BMA_WIDTH);
        wpj.h = GetBitMapAttr(wpj.bm, BMA_HEIGHT);
        if (bmh->bmh_Width && bmh->bmh_Width < wpj.w) wpj.w = bmh->bmh_Width;
        if (bmh->bmh_Height && bmh->bmh_Height < wpj.h) wpj.h = bmh->bmh_Height;
        wpj.obj = o;
    } else
        DisposeDTObject(o);
}

static void wp_entry(void)
{
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;
    wp_read();
    Forbid();                           /* until this code is left */
    wpdone = TRUE;
    wpproc = NULL;
}

/* take over the picture that was read; TRUE if there is one */
static BOOL wp_take(void)
{
    wpdone = FALSE;
    wpobj = wpj.obj;
    wpbm = wpj.obj ? wpj.bm : NULL;
    wpw = wpj.w;
    wph = wpj.h;
    wpj.obj = NULL;
    return wpbm != NULL;
}

static void free_wallpaper(void)
{
    while (wpproc)
        Delay(2);
    if (wpdone)
        wp_take();
    WaitBlit();
    if (wpobj) DisposeDTObject(wpobj);
    wpobj = NULL;
    wpbm = NULL;
    if (wppat) FreeVec(wppat);
    wppat = NULL;
}

static void load_wallpaper(void)
{
    UBYTE *buf, *c;
    LONG len, pos = 12;
    ULONG cl;

    if (!(len = read_file("ENV:Sys/WBPattern.prefs", &buf)))
        return;
    while ((c = next_chunk(buf, len, &pos, ID_PTRN, &cl))) {
        struct WBPatternPrefs *wp = (struct WBPatternPrefs *)c;
        UBYTE *data = c + sizeof(*wp);
        if (cl < sizeof(*wp) || wp->wbp_Which != WBP_ROOT)
            continue;
        if (wp->wbp_DataLength > cl - sizeof(*wp))
            wp->wbp_DataLength = cl - sizeof(*wp);
        if (wp->wbp_Flags & WBPF_PATTERN) {
            LONG n = 32 * (wp->wbp_Depth > 0 ? wp->wbp_Depth : 1), i;
            BOOL any = FALSE;
            for (i = 0; i < wp->wbp_DataLength && i < n; i++)
                if (data[i]) any = TRUE;
            if (any && wp->wbp_Depth > 0 && wp->wbp_DataLength >= n &&
                (wppat = AllocVec(n, MEMF_CHIP))) {
                CopyMem(data, wppat, n);
                wpdepth = wp->wbp_Depth;
            }
        } else if (wp->wbp_DataLength > 1) {
            xstrlcpy(wpj.name, (char *)data, wp->wbp_DataLength + 1 < (LONG)sizeof(wpj.name) ?
                     wp->wbp_DataLength + 1 : sizeof(wpj.name));
            wpplace = wpj.place = wp->wbp_Flags & WBPF_PLACEMENT_MASK;
            wpj.remap = !(wp->wbp_Flags & WBPF_NOREMAP);
            wpj.sw = zdesk->Width;
            wpj.sh = zdesk->Height;
            wpdone = FALSE;
            Forbid();                   /* it clears wpproc: not before this sets it */
            wpproc = CreateNewProcTags(NP_Entry, (ULONG)wp_entry,
                                       NP_Name, (ULONG)"Zorro Wallpaper",
                                       NP_StackSize, 16384,
                                       NP_Priority, -1, TAG_DONE);
            Permit();
            if (!wpproc && !wpdone) {
                wp_read();
                wp_take();
            }
        }
        break;
    }
    FreeVec(buf);
}

static void load_font(void)
{
    UBYTE *buf, *c;
    LONG len, pos = 12;
    ULONG cl;

    if ((len = read_file("ENV:Sys/Font.prefs", &buf))) {
        while ((c = next_chunk(buf, len, &pos, ID_FONT, &cl))) {
            struct FontPrefs *fp = (struct FontPrefs *)c;
            struct TextAttr ta;
            if (cl < sizeof(*fp) || fp->fp_Type != FP_WBFONT)
                continue;
            fpen = fp->fp_FrontPen;
            bpen = fp->fp_BackPen;
            fmode = fp->fp_DrawMode;
            ta = fp->fp_TextAttr;
            ta.ta_Name = (STRPTR)fp->fp_Name;
            dfont = OpenDiskFont(&ta);
            break;
        }
        FreeVec(buf);
    }
    if (dfont)
        SetFont(zdesk->RPort, dfont);
    fonth = zdesk->RPort->Font->tf_YSize;
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

static void fill_bg(struct RastPort *rp, WORD x0, WORD y0, WORD x1, WORD y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= zdesk->Width) x1 = zdesk->Width - 1;
    if (y1 >= zdesk->Height) y1 = zdesk->Height - 1;
    if (x1 < x0 || y1 < y0)
        return;

    if (wpbm && wpw > 0 && wph > 0) {
        if (wpplace == WBPF_PLACEMENT_CENTER) {
            WORD ox = (zdesk->Width - wpw) / 2, oy = (zdesk->Height - wph) / 2;
            WORD ax = x0 > ox ? x0 : ox, ay = y0 > oy ? y0 : oy;
            WORD bx = x1 < ox + wpw - 1 ? x1 : ox + wpw - 1, by = y1 < oy + wph - 1 ? y1 : oy + wph - 1;
            SetAPen(rp, zdri->dri_Pens[BACKGROUNDPEN]);
            RectFill(rp, x0, y0, x1, y1);
            if (bx >= ax && by >= ay)
                BltBitMapRastPort(wpbm, ax - ox, ay - oy, rp, ax, ay, bx - ax + 1, by - ay + 1, 0xC0);
        } else {
            /* tiled (a scaled picture is one big tile) */
            WORD ty;
            for (ty = (y0 / wph) * wph; ty <= y1; ty += wph) {
                WORD tx;
                for (tx = (x0 / wpw) * wpw; tx <= x1; tx += wpw) {
                    WORD ax = tx < x0 ? x0 : tx, ay = ty < y0 ? y0 : ty;
                    WORD bx = tx + wpw - 1 > x1 ? x1 : tx + wpw - 1;
                    WORD by = ty + wph - 1 > y1 ? y1 : ty + wph - 1;
                    BltBitMapRastPort(wpbm, ax - tx, ay - ty, rp, ax, ay, bx - ax + 1, by - ay + 1, 0xC0);
                }
            }
        }
        return;
    }
    if (wppat) {
        SetAfPt(rp, wppat, -4);
        SetAPen(rp, 255);
        SetBPen(rp, 0);
        SetDrMd(rp, JAM2);
        RectFill(rp, x0, y0, x1, y1);
        SetAfPt(rp, NULL, 0);
        return;
    }
    SetAPen(rp, zdri->dri_Pens[BACKGROUNDPEN]);
    SetDrMd(rp, JAM1);
    RectFill(rp, x0, y0, x1, y1);
}

/* the box an icon covers: image and label */
static void icon_box(DIcon *d, struct Rectangle *r)
{
    WORD cx = d->x + d->iw / 2;
    WORD l = d->lw > d->iw ? cx - d->lw / 2 - 2 : d->x;
    WORD rr = d->lw > d->iw ? cx + (d->lw + 1) / 2 + 2 : d->x + d->iw - 1;
    r->MinX = l;
    r->MinY = d->y;
    r->MaxX = rr;
    r->MaxY = d->y + d->ih + 2 + fonth + UT_DOWN(fonth);
}

static BOOL overlaps(const struct Rectangle *a, const struct Rectangle *b)
{
    return a->MinX <= b->MaxX && b->MinX <= a->MaxX && a->MinY <= b->MaxY && b->MinY <= a->MaxY;
}

static void draw_icon(struct RastPort *rp, DIcon *d)
{
    struct Rectangle r;
    WORD tx, ty;
    BOOL wide;
    LONG n = strlen(d->label);
    struct DiskObject *img = d->tdob ? d->tdob : d->dob;

    if (img && GetIconRectangle(rp, img, NULL, &r, ICONDRAWA_Borderless, TRUE, TAG_DONE)) {
        DrawIconState(rp, img, NULL, d->x - r.MinX, d->y - r.MinY,
                      d->sel ? IDS_SELECTED : IDS_NORMAL,
                      ICONDRAWA_Frameless, TRUE,
                      ICONDRAWA_Borderless, TRUE,
                      ICONDRAWA_EraseBackground, FALSE,
                      ICONDRAWA_DrawInfo, (ULONG)zdri,
                      TAG_DONE);
    } else {
        icon_draw_scaled(rp, kind_icon(d->kind), d->x, d->y, 2);
    }
    wide = ut_wide(d->label, n);
    tx = d->x + (d->iw - d->lw) / 2;
    ty = d->y + d->ih + 2;
    if (d->sel) {
        SetAPen(rp, zdri->dri_Pens[FILLPEN]);
        RectFill(rp, tx - 2, ty - 1 - (wide ? UT_UP(fonth) : 0), tx + d->lw + 1, ty + fonth - 1 + (wide ? UT_DOWN(fonth) : 0));
        SetAPen(rp, zdri->dri_Pens[FILLTEXTPEN]);
        SetDrMd(rp, JAM1);
    } else {
        SetAPen(rp, fpen);
        SetBPen(rp, bpen);
        SetDrMd(rp, fmode == JAM2 ? JAM2 : JAM1);
    }
    Move(rp, tx, ty + rp->Font->tf_Baseline);
    ut_text(rp, d->label, n);
    SetDrMd(rp, JAM1);
}

/* repaint one area of the desktop: background and the icons in it */
static void repaint(WORD x0, WORD y0, WORD x1, WORD y1)
{
    struct Region *rg, *old;
    struct Rectangle area = { x0, y0, x1, y1 };
    LONG i;

    if (!zdesk || !(rg = NewRegion()))
        return;
    OrRectRegion(rg, &area);
    LockLayer(0, zdesk->WLayer);
    old = InstallClipRegion(zdesk->WLayer, rg);
    fill_bg(zdesk->RPort, x0, y0, x1, y1);
    for (i = 0; i < nic; i++) {
        struct Rectangle b;
        icon_box(&ic[i], &b);
        if (overlaps(&b, &area))
            draw_icon(zdesk->RPort, &ic[i]);
    }
    InstallClipRegion(zdesk->WLayer, old);
    UnlockLayer(zdesk->WLayer);
    DisposeRegion(rg);
}

static void repaint_icon(DIcon *d)
{
    struct Rectangle b;
    icon_box(d, &b);
    repaint(b.MinX, b.MinY, b.MaxX, b.MaxY);
}

static void repaint_all(void)
{
    if (zdesk)
        repaint(0, 0, zdesk->Width - 1, zdesk->Height - 1);
}

static void handle_refresh(void)
{
    LONG i;
    BeginRefresh(zdesk);
    fill_bg(zdesk->RPort, 0, 0, zdesk->Width - 1, zdesk->Height - 1);
    for (i = 0; i < nic; i++)
        draw_icon(zdesk->RPort, &ic[i]);
    EndRefresh(zdesk, TRUE);
}

/* ------------------------------------------------------------------ */
/* the icons                                                           */

/* the theme's image for an icon, if the theme has one for it */
static void pick_theme(DIcon *d)
{
    d->tdob = NULL;
    if (!ztheme[0] || d->app)
        return;
    d->tdob = theme_for(d->kind, d->owndob ? d->dob : NULL, d->vol ? d->path : NULL);
}

static void measure(DIcon *d)
{
    struct Rectangle r;
    struct DiskObject *img;
    pick_theme(d);
    img = d->tdob ? d->tdob : d->dob;
    if (img && GetIconRectangle(zdesk->RPort, img, NULL, &r, ICONDRAWA_Borderless, TRUE, TAG_DONE)) {
        d->iw = r.MaxX - r.MinX + 1;
        d->ih = r.MaxY - r.MinY + 1;
    } else {
        d->iw = 32;
        d->ih = 32;
    }
    d->lw = ut_length(zdesk->RPort, d->label, strlen(d->label));
}

static void free_icon(DIcon *d)
{
    if (d->dob && d->owndob)
        FreeDiskObject(d->dob);
    d->dob = NULL;
}

/* does d, at x,y, keep clear of every icon already placed? */
static BOOL spot_free(DIcon *d, WORD x, WORD y)
{
    struct Rectangle a, b;
    WORD ox = d->x, oy = d->y;
    LONG i;
    d->x = x;
    d->y = y;
    icon_box(d, &a);
    d->x = ox;
    d->y = oy;
    a.MinX -= 2; a.MinY -= 2; a.MaxX += 2; a.MaxY += 2;
    for (i = 0; i < nic; i++) {
        if (!ic[i].placed || &ic[i] == d)
            continue;
        icon_box(&ic[i], &b);
        if (overlaps(&a, &b))
            return FALSE;
    }
    return TRUE;
}

/* where Workbench puts an icon with no (usable) place: the first free
 * spot down the left edge, then the next column */
static void auto_place(DIcon *d)
{
    WORD gh, col, row, maxh = 0;
    LONG i;
    /* rows as high as the tallest icon (themes have bigger ones) */
    for (i = 0; i < nic; i++)
        if (ic[i].ih > maxh)
            maxh = ic[i].ih;
    gh = (maxh + 12 > GRID_H ? maxh + 12 : GRID_H) + fonth;
    WORD cols = zdesk->Width / GRID_W, rows = (zdesk->Height - 4) / gh;
    if (rows < 1) rows = 1;
    for (col = 0; col < cols; col++) {
        for (row = 0; row < rows; row++) {
            WORD x = 4 + col * GRID_W + (GRID_W - d->iw) / 2, y = 8 + row * gh;
            if (x < 0) x = 0;
            if (spot_free(d, x, y)) {
                d->x = x;
                d->y = y;
                d->placed = TRUE;
                return;
            }
        }
    }
    d->x = 4;
    d->y = 8;
    d->placed = TRUE;
}

/* saved places first, unless one would cover another; then the rest */
static void place_all(BOOL usesaved)
{
    LONG i;
    for (i = 0; i < nic; i++)
        ic[i].placed = FALSE;
    if (usesaved) {
        /* volumes keep their places before left-out icons do */
        for (i = 0; i < nic * 2; i++) {
            DIcon *d = &ic[i % nic];
            if ((i < nic) != d->vol || d->placed)
                continue;
            if (d->hasxy && d->x >= 0 && d->y >= 0 &&
                d->x < zdesk->Width - 8 && d->y < zdesk->Height - 8 && spot_free(d, d->x, d->y))
                d->placed = TRUE;
        }
    }
    for (i = 0; i < nic; i++)
        if (!ic[i].placed)
            auto_place(&ic[i]);
}

static LONG find_icon(const char *path)
{
    LONG i;
    for (i = 0; i < nic; i++)
        if (!ic[i].app && !Stricmp((STRPTR)ic[i].path, (STRPTR)path))
            return i;
    return -1;
}

static struct DiskObject *load_dob(DIcon *d, BOOL *own)
{
    char ip[ZPATH_MAX];
    struct DiskObject *o;
    xstrlcpy(ip, d->path, sizeof(ip));
    if (d->vol)
        xstrlcpy(ip + strlen(ip), "Disk", sizeof(ip) - strlen(ip));
    o = GetIconTags((STRPTR)ip, ICONGETA_FailIfUnavailable, TRUE,
                    ICONGETA_Screen, (ULONG)zscr, TAG_DONE);
    *own = TRUE;
    if (!o) {
        /* no Disk.info: the system's default disk icon */
        o = GetIconTags(NULL, ICONGETA_GetDefaultType, d->vol ? WBDISK :
                        d->kind == KIND_DIR ? WBDRAWER : WBPROJECT,
                        ICONGETA_Screen, (ULONG)zscr, TAG_DONE);
    }
    return o;
}

/* read desktop:// again; icons that stay keep their place and selection */
static void reload(BOOL redraw)
{
    ZListing l;
    ULONG i;
    LONG j, k;
    DIcon *nw;
    LONG nn = 0, max;

    listing_init(&l);
    if (virt_list(VIRT_DESKTOP, &l) != 0) {
        listing_free(&l);
        return;
    }
    /* room for what there is; programs can add AppIcons until the lock */
    max = l.count + 8;
    wbp_lock();
    {
        ZApp *a;
        for (a = wbp_first(); a; a = wbp_next(a))
            max += a->type == ZAPP_ICON;
    }
    wbp_unlock();
    if (max > MAX_DICONS)
        max = MAX_DICONS;
    if (!(nw = AllocVec(sizeof(DIcon) * max, MEMF_CLEAR))) {
        listing_free(&l);
        return;
    }
    /* the mouse may be dragging icons that move to other places now */
    if (redraw && (lasso || dragging))
        draw_outlines(mx1 - mx0, my1 - my0);
    lmb = lasso = dragging = FALSE;
    presshit = lclick = -1;
    for (j = 0; j < nic; j++)
        ic[j].seen = FALSE;
    for (i = 0; i < l.count && nn < max; i++) {
        ZEntry *e = l.ent[i];
        DIcon *d = &nw[nn];
        if (!e->target)
            continue;
        if ((k = find_icon(e->target)) >= 0) {
            *d = ic[k];                 /* keeps dob, place, selection */
            d->hasxy = TRUE;
            ic[k].seen = TRUE;
            ic[k].dob = NULL;
        } else {
            xstrlcpy(d->path, e->target, sizeof(d->path));
            xstrlcpy(d->label, e->name, sizeof(d->label));
            d->vol = e->kind == KIND_VOLUME;
            d->kind = e->kind;
            d->dob = load_dob(d, &d->owndob);
            measure(d);
            if (d->dob && d->dob->do_CurrentX != (LONG)NO_ICON_POSITION &&
                d->dob->do_CurrentY != (LONG)NO_ICON_POSITION) {
                d->x = d->dob->do_CurrentX;
                d->y = d->dob->do_CurrentY;
                d->hasxy = TRUE;
            }
        }
        nn++;
    }
    listing_free(&l);

    /* the AppIcons programs put on Workbench */
    wbp_lock();
    {
        ZApp *a;
        for (a = wbp_first(); a && nn < max; a = wbp_next(a)) {
            DIcon *d = &nw[nn];
            if (a->type != ZAPP_ICON)
                continue;
            for (k = 0; k < nic; k++)
                if (ic[k].app == a->serial)
                    break;
            if (k < nic) {
                *d = ic[k];
                d->hasxy = TRUE;
                ic[k].dob = NULL;
            } else {
                d->app = a->serial;
                d->kind = KIND_FILE;
                xstrlcpy(d->label, a->text, sizeof(d->label));
                if (a->dob && (d->dob = DupDiskObject(a->dob, TAG_DONE))) {
                    d->owndob = TRUE;
                    LayoutIcon(d->dob, zscr, TAG_DONE);
                }
                measure(d);
                if (d->dob && d->dob->do_CurrentX != (LONG)NO_ICON_POSITION &&
                    d->dob->do_CurrentY != (LONG)NO_ICON_POSITION) {
                    d->x = d->dob->do_CurrentX;
                    d->y = d->dob->do_CurrentY;
                    d->hasxy = TRUE;
                }
            }
            nn++;
        }
    }
    wbp_unlock();

    for (j = 0; j < nic; j++)
        free_icon(&ic[j]);
    if (ic)
        FreeVec(ic);
    ic = nw;
    nic = nn;
    place_all(TRUE);
    if (redraw)
        repaint_all();
}

/* ------------------------------------------------------------------ */
/* actions                                                             */

static LONG hit(WORD x, WORD y)
{
    LONG i;
    for (i = nic - 1; i >= 0; i--) {
        struct Rectangle b;
        icon_box(&ic[i], &b);
        if (x >= b.MinX && x <= b.MaxX && y >= b.MinY && y <= b.MaxY)
            return i;
    }
    return -1;
}

static void select_none(LONG except)
{
    LONG i;
    for (i = 0; i < nic; i++)
        if (ic[i].sel && i != except) {
            ic[i].sel = FALSE;
            repaint_icon(&ic[i]);
        }
}

static void open_icon(DIcon *d)
{
    BOOL drawer;
    if (d->app) {
        wbp_send(d->app, AMCLASSICON_Open, 0, NULL, d->x, d->y);
        return;
    }
    drawer = d->vol || d->kind == KIND_DIR || d->kind == KIND_LINKDIR;
    if (drawer) {
        gui_show(d->path);
        return;
    }
    if (is_module(d->path)) {
        gui_message("Zorro", "This is a part that programs use: it cannot be started.");
        return;
    }
    if (!wb_open(d->path, NULL)) {
        char msg[ZPATH_MAX + 64];
        snprintf(msg, sizeof(msg), "Workbench could not open\n\"%s\".", d->label);
        gui_message("Zorro", msg);
    }
}

static void open_selected(void)
{
    LONG i;
    for (i = 0; i < nic; i++)
        if (ic[i].sel)
            open_icon(&ic[i]);
}

static void snapshot(DIcon *d)
{
    char ip[ZPATH_MAX];
    if (!d->dob || !d->owndob || d->app)
        return;
    xstrlcpy(ip, d->path, sizeof(ip));
    if (d->vol)
        xstrlcpy(ip + strlen(ip), "Disk", sizeof(ip) - strlen(ip));
    d->dob->do_CurrentX = d->x;
    d->dob->do_CurrentY = d->y;
    PutIconTags((STRPTR)ip, d->dob, ICONPUTA_OnlyUpdatePosition, TRUE, TAG_DONE);
}

static void info_icon(DIcon *d)
{
    char dir[ZPATH_MAX];
    BPTR lk;
    const char *name;
    if (d->app)
        return;
    if (d->vol) {
        xstrlcpy(dir, d->path, sizeof(dir));
        name = "Disk";
    } else {
        xstrlcpy(dir, d->path, sizeof(dir));
        path_parent(dir);
        name = path_file(d->path);
    }
    if ((lk = Lock((STRPTR)dir, SHARED_LOCK))) {
        WBInfo(lk, (STRPTR)name, zscr);
        UnLock(lk);
    }
}

/* take a left-out icon back: drop its line from the volume's .backdrop */
static void put_away(DIcon *d)
{
    char vol[40], bd[48], rel[ZPATH_MAX], line[ZPATH_MAX];
    const char *colon = strchr(d->path, ':');
    BPTR in;
    UBYTE *keep;
    LONG kl = 0, cap = 8192, size;

    if (d->vol || !colon || colon - d->path >= (LONG)sizeof(vol) - 1)
        return;
    memcpy(vol, d->path, colon - d->path);
    vol[colon - d->path] = 0;
    snprintf(bd, sizeof(bd), "%s:.backdrop", vol);
    snprintf(rel, sizeof(rel), ":%s", colon + 1);
    if (!(in = Open((STRPTR)bd, MODE_OLDFILE)))
        return;
    Seek(in, 0, OFFSET_END);
    if ((size = Seek(in, 0, OFFSET_BEGINNING)) > 0)
        cap = size + 2;                 /* all of it: what does not fit would be lost */
    if (!(keep = AllocVec(cap, MEMF_ANY))) {
        Close(in);
        return;
    }
    {
        while (FGets(in, line, sizeof(line))) {
            LONG n = strlen(line);
            while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
                line[--n] = 0;
            if (!n || !Stricmp((STRPTR)line, (STRPTR)rel))
                continue;
            if (kl + n + 1 < cap) {
                memcpy(keep + kl, line, n);
                kl += n;
                keep[kl++] = '\n';
            }
        }
        Close(in);
        safe_write(bd, keep, kl);
    }
    FreeVec(keep);
}

/* Workbench's Leave Out: add ":dir/name" lines to the volume's .backdrop */
void desktop_leave_out(const char **paths, ULONG n)
{
    ULONG i;
    char real[ZPATH_MAX], bd[48], line[ZPATH_MAX];
    for (i = 0; i < n; i++) {
        BPTR lk = Lock((STRPTR)paths[i], SHARED_LOCK), fh;
        char *colon;
        BOOL have = FALSE;
        if (!lk)
            continue;
        /* the real volume name, not an assign like SYS: */
        if (!NameFromLock(lk, real, sizeof(real))) {
            UnLock(lk);
            continue;
        }
        UnLock(lk);
        lone_icon(real);
        if (!(colon = strchr(real, ':')) || !colon[1] || colon - real > 30)
            continue;               /* a disk is on the desktop already */
        snprintf(bd, sizeof(bd), "%.*s:.backdrop", (int)(colon - real), real);
        if ((fh = Open((STRPTR)bd, MODE_OLDFILE))) {
            while (!have && FGets(fh, line, sizeof(line))) {
                LONG l = strlen(line);
                while (l && (line[l - 1] == '\n' || line[l - 1] == '\r'))
                    line[--l] = 0;
                have = !Stricmp((STRPTR)line, (STRPTR)colon);
            }
            Close(fh);
        }
        if (have)
            continue;
        if (!(fh = Open((STRPTR)bd, MODE_READWRITE)))
            continue;
        Seek(fh, 0, OFFSET_END);
        FPuts(fh, (STRPTR)colon);
        FPutC(fh, '\n');
        Close(fh);
    }
    if (zdesk)
        reload(TRUE);
}

/* Format Disk: Workbench passes the disk to SYS:System/Format */
static void format_disk(DIcon *d)
{
    if (!d->vol || d->app)
        return;
    desktop_format(d->path);
}

/* also from the Places menu: path is a volume, "Name:" */
void desktop_format(const char *path)
{
    BPTR lk;
    if (!strcmp(theme_volume_key(path), "media-memory")) {
        gui_message("Zorro", "The RAM Disk cannot be formatted.");
        return;
    }
    if (!(lk = Lock((STRPTR)path, SHARED_LOCK)))
        return;
    if (!OpenWorkbenchObject((STRPTR)"SYS:System/Format",
                             WBOPENA_ArgLock, (ULONG)lk,
                             WBOPENA_ArgName, (ULONG)"",
                             TAG_DONE))
        gui_message("Zorro", "Could not start SYS:System/Format.");
    UnLock(lk);
}

static BOOL is_trash(DIcon *d)
{
    return !d->app && d->dob && d->dob->do_Type == WBGARBAGE;
}

/* Empty Trash: delete what is in the trashcan drawer */
static void empty_trash(DIcon *d)
{
    BPTR lk;
    struct FileInfoBlock *fib;
    char **v;
    ULONG n = 0, i, cap = 256;
    char q[96];
    struct EasyStruct es = { sizeof(es), 0, (UBYTE *)"Zorro - Empty Trash", (UBYTE *)"%s",
                             (UBYTE *)"Delete|Cancel" };

    if (!(v = AllocVec(cap * sizeof(char *), MEMF_ANY | MEMF_CLEAR)))
        return;
    if ((lk = Lock((STRPTR)d->path, SHARED_LOCK))) {
        if ((fib = AllocDosObject(DOS_FIB, NULL))) {
            if (Examine(lk, fib))
                while (ExNext(lk, fib)) {
                    if (n == cap) {
                        char **v2 = AllocVec(cap * 2 * sizeof(char *), MEMF_ANY);
                        if (!v2)
                            break;
                        CopyMem(v, v2, n * sizeof(char *));
                        FreeVec(v);
                        v = v2;
                        cap *= 2;
                    }
                    LONG l = strlen(d->path) + strlen((char *)fib->fib_FileName) + 2;
                    if ((v[n] = AllocVec(l, MEMF_ANY))) {
                        path_join(v[n], l, d->path, (char *)fib->fib_FileName);
                        n++;
                    }
                }
            FreeDosObject(DOS_FIB, fib);
        }
        UnLock(lk);
    }
    if (!n)
        gui_message("Zorro", "The trash is empty.");
    else {
        snprintf(q, sizeof(q), "Permanently delete the %lu items in \"%s\"?", (unsigned long)n, d->label);
        if (gui_easy(zdesk, &es, NULL, (ULONG)q) == 1)
            fileops_delete_paths((const char **)v, n);
    }
    for (i = 0; i < n; i++)
        FreeVec(v[i]);
    FreeVec(v);
}

/* the grid auto_place uses: cell col,row -> the place of an icon in it */
static WORD row_h(void)
{
    WORD maxh = 0;
    LONG i;
    for (i = 0; i < nic; i++)
        if (ic[i].ih > maxh)
            maxh = ic[i].ih;
    return (maxh + 12 > GRID_H ? maxh + 12 : GRID_H) + fonth;
}

static WORD cell_x(DIcon *d, WORD col)
{
    WORD x = 4 + col * GRID_W + (GRID_W - d->iw) / 2;
    return x < 0 ? 0 : x;
}

/* Clean Up: every icon to the free cell nearest to where it is, so that
 * the order and groups the user made stay; only the lines get straight.
 * Icons are taken column by column, top to bottom, as they stand. */
static void clean_up(void)
{
    WORD gh = row_h(), cols = zdesk->Width / GRID_W, rows = (zdesk->Height - 4) / gh;
    UBYTE *used;
    LONG *order, i, j, n = 0;

    if (cols < 1) cols = 1;
    if (rows < 1) rows = 1;
    used = AllocVec(cols * rows, MEMF_CLEAR);
    order = AllocVec((nic + 1) * sizeof(LONG), MEMF_ANY);
    if (!used || !order) {
        if (used) FreeVec(used);
        if (order) FreeVec(order);
        return;
    }
    for (i = 0; i < nic; i++) {
        /* the cell an icon's middle is in, as a sort key */
        WORD ci = (ic[i].x + ic[i].iw / 2 - 4) / GRID_W, ri = (ic[i].y + ic[i].ih / 2 - 8 + gh / 2) / gh;
        LONG k = (LONG)ci * 4096 + ri * 8 + 0;
        for (j = n; j > 0; j--) {
            DIcon *o = &ic[order[j - 1]];
            WORD co = (o->x + o->iw / 2 - 4) / GRID_W, ro = (o->y + o->ih / 2 - 8 + gh / 2) / gh;
            LONG ko = (LONG)co * 4096 + ro * 8;
            if (ko < k || (ko == k && o->y <= ic[i].y))
                break;
            order[j] = order[j - 1];
        }
        order[j] = i;
        n++;
        ic[i].placed = FALSE;
    }
    for (j = 0; j < n; j++) {
        DIcon *d = &ic[order[j]];
        LONG mx = d->x + d->iw / 2, my = d->y + d->ih / 2;
        LONG best = -1, bestd = 0x7fffffff, bestfree = -1, bestfd = 0x7fffffff, c;
        for (c = 0; c < cols * rows; c++) {
            WORD col = c / rows, row = c % rows;
            LONG dx, dy, dist;
            if (used[c])
                continue;
            dx = cell_x(d, col) + d->iw / 2 - mx;
            dy = 8 + row * gh + d->ih / 2 - my;
            dist = dx * dx + dy * dy;
            if (dist < bestd) {
                bestd = dist;
                best = c;
            }
            /* a cell where a long name would cover nobody is better */
            if (dist < bestfd && spot_free(d, cell_x(d, col), 8 + row * gh)) {
                bestfd = dist;
                bestfree = c;
            }
        }
        if (bestfree >= 0)
            best = bestfree;
        if (best >= 0) {
            used[best] = 1;
            d->x = cell_x(d, best / rows);
            d->y = 8 + (best % rows) * gh;
            d->placed = TRUE;
        } else
            auto_place(d);              /* more icons than cells */
        d->hasxy = TRUE;                /* until a reload: Snapshot All keeps it */
    }
    FreeVec(used);
    FreeVec(order);
    repaint_all();
}

/* Clean Up By: all in a new order, the disks first, down the columns */
static int bykey;

static void stamp(DIcon *d, struct DateStamp *ds, ULONG *size)
{
    struct FileInfoBlock *fib;
    BPTR l;
    memset(ds, 0, sizeof(*ds));
    *size = 0;
    if (d->app || !(l = Lock((STRPTR)d->path, SHARED_LOCK)))
        return;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib)) {
            *ds = fib->fib_Date;
            *size = fib->fib_DirEntryType > 0 ? 0 : fib->fib_Size;
        }
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(l);
}

static BOOL comes_first(DIcon *a, DIcon *b, struct DateStamp *da, struct DateStamp *db, ULONG sa, ULONG sb)
{
    LONG c = 0;
    if (a->vol != b->vol)
        return a->vol;
    switch (bykey) {
    case DM_BYTYPE: c = (LONG)a->kind - (LONG)b->kind; break;
    case DM_BYDATE: c = -CompareDates(da, db); break;          /* the newest first */
    case DM_BYSIZE: c = sa > sb ? -1 : sa < sb ? 1 : 0; break; /* the biggest first */
    }
    if (!c)
        c = Stricmp((STRPTR)a->label, (STRPTR)b->label);
    return c < 0;
}

static void clean_up_by(int key)
{
    LONG *order, i, j;
    struct DateStamp *ds;
    ULONG *sz;
    bykey = key;
    order = AllocVec((nic + 1) * sizeof(LONG), MEMF_ANY);
    ds = AllocVec((nic + 1) * sizeof(struct DateStamp), MEMF_CLEAR);
    sz = AllocVec((nic + 1) * sizeof(ULONG), MEMF_CLEAR);
    if (order && ds && sz) {
        for (i = 0; i < nic; i++) {
            if (key == DM_BYDATE || key == DM_BYSIZE)
                stamp(&ic[i], &ds[i], &sz[i]);
            for (j = i; j > 0 && comes_first(&ic[i], &ic[order[j - 1]], &ds[i], &ds[order[j - 1]],
                                             sz[i], sz[order[j - 1]]); j--)
                order[j] = order[j - 1];
            order[j] = i;
        }
        for (i = 0; i < nic; i++)
            ic[i].placed = FALSE;
        for (i = 0; i < nic; i++) {
            auto_place(&ic[order[i]]);
            ic[order[i]].hasxy = TRUE;
        }
        repaint_all();
    }
    if (order) FreeVec(order);
    if (ds) FreeVec(ds);
    if (sz) FreeVec(sz);
}

static void execute_command(void)
{
    static char cmd[512];
    if (!gui_ask("Execute Command", "Command:", cmd, sizeof(cmd)) || !cmd[0])
        return;
    {
        BPTR con = Open((STRPTR)"CON:0/40/640/200/Zorro Output/AUTO/CLOSE/WAIT", MODE_NEWFILE), old;
        if (!con) {
            gui_message("Zorro", "The command could not be started.");
            return;
        }
        old = cd_sys();
        if (SystemTags((STRPTR)cmd, SYS_Input, (ULONG)con, SYS_Output, 0,
                       SYS_Asynch, TRUE, NP_StackSize, 16384, TAG_DONE) == -1)
            Close(con);
        cd_back(old);
    }
}

static BOOL menu_pick(ULONG id)
{
    LONG i;
    if (id >= DM_APPBASE && id < DM_APPBASE + MAX_TOOLS) {
        /* the selected icons go with it, as on Workbench */
        const char *v[64];
        LONG n = selected_paths(v, 64, FALSE);
        wbp_send(toolserial[id - DM_APPBASE], 0, n, v, 0, 0);
        return TRUE;
    }
    if (id >= DM_PROGBASE && id < DM_PROGBASE + PROGRAMS_MAX) {
        programs_run(id - DM_PROGBASE);
        return TRUE;
    }
    switch (id) {
    case DM_OPEN:     open_selected(); break;
    case DM_INFO:
        for (i = 0; i < nic; i++)
            if (ic[i].sel)
                info_icon(&ic[i]);
        break;
    case DM_SNAPSHOT:
        for (i = 0; i < nic; i++)
            if (ic[i].sel)
                snapshot(&ic[i]);
        break;
    case DM_SNAPALL:
        for (i = 0; i < nic; i++)
            snapshot(&ic[i]);
        break;
    case DM_CLEANUP:  clean_up(); break;
    case DM_BYNAME: case DM_BYTYPE: case DM_BYDATE: case DM_BYSIZE:
        clean_up_by(id);
        break;
    case DM_FORMAT: {
        LONG k = -1;
        for (i = 0; i < nic; i++)
            if (ic[i].sel && ic[i].vol) {
                k = i;
                break;
            }
        if (k < 0)
            gui_message("Zorro", "Select the disk to format first.");
        else
            format_disk(&ic[k]);
        break;
    }
    case DM_EMPTYTRASH: {
        BOOL done = FALSE;
        for (i = 0; i < nic; i++)
            if (ic[i].sel && is_trash(&ic[i])) {
                empty_trash(&ic[i]);
                done = TRUE;
            }
        if (!done)
            gui_message("Zorro", "Select a trashcan first.");
        break;
    }
    case DM_PUTAWAY:
        for (i = 0; i < nic; i++)
            if (ic[i].sel)
                put_away(&ic[i]);
        reload(TRUE);
        break;
    case DM_SELALL:
        for (i = 0; i < nic; i++)
            ic[i].sel = TRUE;
        repaint_all();
        break;
    case DM_BROWSER:  gui_show(NULL); break;
    case DM_EXECUTE:  execute_command(); break;
    case DM_WALLPAPER: wallpaper_pick(zdesk); break;
    case DM_NETWORK:  tool_run("ZorroNet", NULL); break;
    case DM_WEB:      web_run(); break;
    case DM_DISKTOOL: tool_run("ZorroDisk", NULL); break;
    case DM_HISTORY:  tool_run("ZorroHistory", NULL); break;
    case DM_SCREENSHOT: tool_run("ZorroShot", NULL); break;
    case DM_KEYBOARD: tool_run("ZorroKeys", NULL); break;
    case DM_REPORT:   tool_run("ZorroReport", "SHOW"); break;
    case DM_METER:    tool_run("ZorroMeter", NULL); break;
    case DM_AMIPART:  prog_run("AmiPart"); break;
    case DM_IGAME:    prog_run("iGame"); break;
    case DM_EDITPROGRAMS: programs_edit(); break;
    case DM_UNDO:       fileops_undo(); break;
    case DM_OPS:        operations_window(TRUE); break;
    case DM_NEWVERSION: tool_run("ZorroUpdate", NULL); break;
    case DM_SETWALL:
        for (i = 0; i < nic; i++)
            if (ic[i].sel) {
                wallpaper_set(ic[i].path);
                break;
            }
        break;
    case DM_REDRAW:   repaint_all(); break;
    case DM_UPDATE:   reload(TRUE); break;
    case DM_ABOUT:
        gui_message("About Zorro",
                    "Zorro " ZORRO_VERSION " (" ZORRO_DATE ")\n"
                    "File manager and desktop for AmigaOS 3.2");
        break;
    case DM_QUIT: {
        struct EasyStruct es = { sizeof(es), 0, (UBYTE *)"Zorro",
                                 (UBYTE *)"Close the Zorro desktop?\nWorkbench's own icons come back.",
                                 (UBYTE *)"Close|Cancel" };
        if (gui_easy(zdesk, &es, NULL) == 1 && (zwins || fileops_may_quit()))
            return FALSE;
        break;
    }
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* right-click menu on an icon                                         */

/* the right button over an icon opens its menu, elsewhere the menu bar
 * (RMBTRAP follows the pointer; changing it under Forbid is allowed) */
static void rmb_track(WORD x, WORD y)
{
    BOOL want = !lmb && y >= 0, have = (zdesk->Flags & WFLG_RMBTRAP) != 0;
    if (want == have)
        return;
    Forbid();
    if (want)
        zdesk->Flags |= WFLG_RMBTRAP;
    else
        zdesk->Flags &= ~WFLG_RMBTRAP;
    Permit();
}

/* the right button on empty desktop space */
static BOOL desk_menu(void)
{
    CtxItem it[CTX_MAX];
    int n = 0;
    ULONG cmd;
    select_none(-1);
#define ADD(l, c, f) do { it[n].label = (l); it[n].key = NULL; it[n].cmd = (c); it[n].flags = (f); it[n].sub = NULL; n++; } while (0)
    ADD("File Manager", DM_BROWSER, 0);
    ADD("Web Browser", DM_WEB, 0);
    ADD("Open Shell", DM_SHELL, 0);
    ADD("Execute Command...", DM_EXECUTE, 0);
    ADD("", 0, CTX_SEP);
    if (fileops_undo_text())
        ADD(fileops_undo_text(), DM_UNDO, 0);
    ADD("Select All Icons", DM_SELALL, 0);
    ADD("Clean Up", DM_CLEANUP, 0);
    ADD("Clean Up by Name", DM_BYNAME, 0);
    ADD("Snapshot All", DM_SNAPALL, 0);
    ADD("Update", DM_UPDATE, 0);
    ADD("", 0, CTX_SEP);
    ADD("Change Wallpaper...", DM_WALLPAPER, 0);
    ADD("Network...", DM_NETWORK, 0);
    ADD("About Zorro...", DM_ABOUT, 0);
#undef ADD
    cmd = ctxmenu_run(zdesk, zscr->MouseX, zscr->MouseY, it, n);
    handle_refresh();                   /* where the menu was, before any requester */
    if (cmd == DM_SHELL) {
        BPTR nil = Open((STRPTR)"NIL:", MODE_NEWFILE), old = cd_sys();
        if (SystemTags((STRPTR)"NewShell WINDOW \"CON:40/40/640/200/Zorro Shell/AUTO/CLOSE\"",
                       SYS_Input, (ULONG)nil, SYS_Output, 0, SYS_Asynch, TRUE,
                       NP_StackSize, 16384, TAG_DONE) == -1 && nil)
            Close(nil);
        cd_back(old);
        return TRUE;
    }
    return cmd ? menu_pick(cmd) : TRUE;
}

static BOOL icon_menu(WORD x, WORD y)
{
    CtxItem it[CTX_MAX];
    int n = 0;
    LONG k = hit(x, y), i;
    DIcon *d;
    ULONG cmd;
    BOOL file;
    if (k < 0)
        return desk_menu();
    d = &ic[k];
    if (!d->sel) {
        select_none(k);
        d->sel = TRUE;
        repaint_icon(d);
    }
    file = !d->vol && !d->app;
#define ADD(l, c, f) do { it[n].label = (l); it[n].key = NULL; it[n].cmd = (c); it[n].flags = (f); it[n].sub = NULL; n++; } while (0)
    ADD("Open", DM_OPEN, 0);
    if (file && d->kind == KIND_IMAGE)
        ADD("Set as Wallpaper", DM_SETWALL, 0);
    if (!d->app) {
        ADD("", 0, CTX_SEP);
        ADD("Information...", DM_INFO, 0);
        ADD("Snapshot", DM_SNAPSHOT, d->owndob ? 0 : CTX_OFF);
        if (file)
            ADD("Put Away", DM_PUTAWAY, 0);
        if (d->vol)
            ADD("Format Disk...", DM_FORMAT, 0);
        if (is_trash(d)) {
            ADD("", 0, CTX_SEP);
            ADD("Empty Trash", DM_EMPTYTRASH, 0);
        }
    }
#undef ADD
    cmd = ctxmenu_run(zdesk, zscr->MouseX, zscr->MouseY, it, n);
    handle_refresh();                   /* where the menu was, before any requester */
    if (!cmd || !zdesk)
        return TRUE;
    /* Format and Empty Trash act on the icon that was clicked */
    if (cmd == DM_FORMAT || cmd == DM_EMPTYTRASH) {
        for (i = 0; i < nic; i++)
            if (&ic[i] == d) {
                if (cmd == DM_FORMAT) format_disk(d);
                else empty_trash(d);
            }
        return TRUE;
    }
    return menu_pick(cmd);
}

/* for the file manager windows: the right button over a desktop icon
 * while one of them is the active window */
BOOL desktop_icon_at(WORD sx, WORD sy)
{
    struct Layer *ly;
    if (!zdesk || sy < zdesk->TopEdge)
        return FALSE;
    LockLayerInfo(&zscr->LayerInfo);
    ly = WhichLayer(&zscr->LayerInfo, sx, sy);
    UnlockLayerInfo(&zscr->LayerInfo);
    return ly == zdesk->WLayer;
}

void desktop_icon_menu(WORD sx, WORD sy)
{
    if (!zdesk)
        return;
    ActivateWindow(zdesk);
    icon_menu(sx - zdesk->LeftEdge, sy - zdesk->TopEdge);
}

/* ------------------------------------------------------------------ */
/* mouse                                                               */

/* outlines while dragging or lassoing, drawn and undrawn by XOR */
static void draw_outlines(WORD dx, WORD dy)
{
    struct RastPort *rp = zdesk->RPort;
    LONG i;
    SetDrMd(rp, COMPLEMENT);
    SetDrPt(rp, 0xCCCC);
    if (lasso) {
        WORD x0 = mx0 < mx1 ? mx0 : mx1, x1 = mx0 < mx1 ? mx1 : mx0;
        WORD y0 = my0 < my1 ? my0 : my1, y1 = my0 < my1 ? my1 : my0;
        Move(rp, x0, y0); Draw(rp, x1, y0); Draw(rp, x1, y1); Draw(rp, x0, y1); Draw(rp, x0, y0 + 1);
    } else {
        for (i = 0; i < nic; i++) {
            WORD x0, y0, x1, y1;
            if (!ic[i].sel)
                continue;
            x0 = ic[i].x + dx;
            y0 = ic[i].y + dy;
            x1 = x0 + ic[i].iw - 1;
            y1 = y0 + ic[i].ih - 1;
            Move(rp, x0, y0); Draw(rp, x1, y0); Draw(rp, x1, y1); Draw(rp, x0, y1); Draw(rp, x0, y0 + 1);
        }
    }
    SetDrPt(rp, 0xFFFF);
    SetDrMd(rp, JAM1);
}

static void mouse_down(WORD x, WORD y, UWORD qual, ULONG secs, ULONG mics)
{
    LONG h = hit(x, y);
    BOOL shift = (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
    BOOL dbl = h >= 0 && h == lclick && DoubleClick(lsecs, lmics, secs, mics);

    lmb = TRUE;
    mx0 = mx1 = x;
    my0 = my1 = y;
    presshit = h;
    lsecs = secs;
    lmics = mics;
    lclick = dbl ? -1 : h;

    if (h < 0) {
        if (!shift)
            select_none(-1);
        lasso = TRUE;
        draw_outlines(0, 0);
        return;
    }
    if (shift) {
        ic[h].sel = !ic[h].sel;
        repaint_icon(&ic[h]);
    } else if (!ic[h].sel) {
        select_none(h);
        ic[h].sel = TRUE;
        repaint_icon(&ic[h]);
    }
    if (dbl) {
        lmb = FALSE;
        select_none(-1);
        open_icon(&ic[h]);
    }
}

static void mouse_move(WORD x, WORD y)
{
    if (!lmb)
        return;
    if (lasso) {
        draw_outlines(0, 0);
        mx1 = x;
        my1 = y;
        draw_outlines(0, 0);
        return;
    }
    if (presshit < 0 || !ic[presshit].sel)
        return;
    if (!dragging) {
        if (x - mx0 < DRAG_START && mx0 - x < DRAG_START && y - my0 < DRAG_START && my0 - y < DRAG_START)
            return;
        dragging = TRUE;
    } else
        draw_outlines(mx1 - mx0, my1 - my0);
    mx1 = x;
    my1 = y;
    draw_outlines(mx1 - mx0, my1 - my0);
}

/* the paths of the selected icons, AppIcons left out */
static LONG selected_paths(const char **v, LONG max, BOOL novol)
{
    LONG i, n = 0;
    for (i = 0; i < nic && n < max; i++)
        if (ic[i].sel && !ic[i].app && !(novol && ic[i].vol))
            v[n++] = ic[i].path;
    return n;
}

static LONG hit_unselected(WORD x, WORD y)
{
    LONG i;
    for (i = nic - 1; i >= 0; i--) {
        struct Rectangle b;
        if (ic[i].sel)
            continue;
        icon_box(&ic[i], &b);
        if (x >= b.MinX && x <= b.MaxX && y >= b.MinY && y <= b.MaxY)
            return i;
    }
    return -1;
}

/* into a disk or drawer of the desktop. What goes to a trashcan is thrown
 * away: a copy of it there would help nobody */
static void to_folder(const char **v, ULONG n, DIcon *d, BOOL move, BOOL canmove)
{
    BOOL trash = is_trash(d);
    if (trash && !canmove) {
        gui_flash("These cannot be moved to the Trashcan");
        return;
    }
    fileops_transfer(v, n, d->path, canmove && (move || trash));
}

/* icons let go at x,y: TRUE if something took them (they stay put) */
static BOOL drop(WORD x, WORD y)
{
    const char *v[64];
    LONG n, t = hit_unselected(x, y);
    WORD sx = zdesk->LeftEdge + x, sy = zdesk->TopEdge + y;
    struct Layer *ly;
    struct Window *w = NULL;

    if (t >= 0) {
        DIcon *d = &ic[t];
        if (d->app) {
            n = selected_paths(v, 64, FALSE);
            if (n)
                wbp_send(d->app, AMCLASSICON_Open, n, v, x, y);
            return TRUE;
        }
        if (d->vol || d->kind == KIND_DIR || d->kind == KIND_LINKDIR) {
            if ((n = selected_paths(v, 64, TRUE)))
                to_folder(v, n, d, FALSE, TRUE);
            return TRUE;
        }
        if (d->kind == KIND_EXEC) {
            /* a program started with the icons as its arguments */
            LONG i;
            struct TagItem tags[64 * 2 + 1];
            BPTR locks[64];
            char dirs[8][ZPATH_MAX];
            n = selected_paths(v, 8, FALSE);
            for (i = 0; i < n; i++) {
                xstrlcpy(dirs[i], v[i], ZPATH_MAX);
                path_parent(dirs[i]);
                locks[i] = Lock((STRPTR)dirs[i], SHARED_LOCK);
                tags[i * 2].ti_Tag = WBOPENA_ArgLock;
                tags[i * 2].ti_Data = (ULONG)locks[i];
                tags[i * 2 + 1].ti_Tag = WBOPENA_ArgName;
                tags[i * 2 + 1].ti_Data = (ULONG)path_file(v[i]);
            }
            tags[n * 2].ti_Tag = TAG_DONE;
            wb_open(d->path, tags);
            for (i = 0; i < n; i++)
                if (locks[i]) UnLock(locks[i]);
            return TRUE;
        }
        return FALSE;
    }

    LockLayerInfo(&zscr->LayerInfo);
    if ((ly = WhichLayer(&zscr->LayerInfo, sx, sy)))
        w = (struct Window *)ly->Window;
    UnlockLayerInfo(&zscr->LayerInfo);
    if (!w || w == zdesk)
        return FALSE;
    {
        ZWinCtx *c;
        FOR_WINDOWS(c)
            if (c->win == w)
                zcur = c;
    }
    {
        /* into the folder of the pane (or the folder) under the pointer */
        char dest[ZPATH_MAX];
        Pane *p;
        if (gui_drop_target(w, sx, sy, dest, sizeof(dest), &p)) {
            if (dest[0] && !(p && p->arc) && (n = selected_paths(v, 64, TRUE)))
                fileops_transfer(v, n, dest, FALSE);
            return TRUE;
        }
    }
    {
        ULONG s = wbp_appwindow(w);
        if (s && (n = selected_paths(v, 64, FALSE)))
            wbp_send(s, 0, n, v, sx - w->LeftEdge, sy - w->TopEdge);
    }
    return TRUE;                        /* never under another window */
}

/* files dragged out of a file manager window, let go at screen sx,sy */
void desktop_drop(const char **v, ULONG n, WORD sx, WORD sy, BOOL move, BOOL canmove)
{
    LONG t;
    if (!zdesk || !n)
        return;
    t = hit_unselected(sx - zdesk->LeftEdge, sy - zdesk->TopEdge);
    if (t < 0) {
        gui_flash("Use Leave Out to put files on the desktop");
        return;
    }
    {
        DIcon *d = &ic[t];
        if (d->app)
            wbp_send(d->app, AMCLASSICON_Open, n, v, sx - zdesk->LeftEdge, sy - zdesk->TopEdge);
        else if (d->vol || d->kind == KIND_DIR || d->kind == KIND_LINKDIR)
            to_folder(v, n, d, move, canmove);
    }
}

static void mouse_up(void)
{
    LONG i;
    if (!lmb)
        return;
    lmb = FALSE;
    if (lasso) {
        struct Rectangle a;
        draw_outlines(0, 0);
        lasso = FALSE;
        a.MinX = mx0 < mx1 ? mx0 : mx1; a.MaxX = mx0 < mx1 ? mx1 : mx0;
        a.MinY = my0 < my1 ? my0 : my1; a.MaxY = my0 < my1 ? my1 : my0;
        for (i = 0; i < nic; i++) {
            struct Rectangle b;
            icon_box(&ic[i], &b);
            if (overlaps(&a, &b) && !ic[i].sel) {
                ic[i].sel = TRUE;
                repaint_icon(&ic[i]);
            }
        }
        return;
    }
    if (dragging) {
        WORD dx = mx1 - mx0, dy = my1 - my0;
        draw_outlines(dx, dy);
        dragging = FALSE;
        if (drop(mx1, my1))
            return;
        for (i = 0; i < nic; i++) {
            if (!ic[i].sel)
                continue;
            ic[i].ox = ic[i].x;
            ic[i].oy = ic[i].y;
            ic[i].x += dx;
            ic[i].y += dy;
            if (ic[i].x < 0) ic[i].x = 0;
            if (ic[i].y < 0) ic[i].y = 0;
            if (ic[i].x > zdesk->Width - ic[i].iw) ic[i].x = zdesk->Width - ic[i].iw;
            if (ic[i].y > zdesk->Height - ic[i].ih - fonth - 2) ic[i].y = zdesk->Height - ic[i].ih - fonth - 2;
            ic[i].hasxy = TRUE;
        }
        /* all have moved: now clear where they were, then show them */
        for (i = 0; i < nic; i++)
            if (ic[i].sel) {
                struct Rectangle b;
                WORD mx = ic[i].x - ic[i].ox, my = ic[i].y - ic[i].oy;
                icon_box(&ic[i], &b);
                repaint(b.MinX - mx, b.MinY - my, b.MaxX - mx, b.MaxY - my);
            }
        for (i = 0; i < nic; i++)
            if (ic[i].sel)
                repaint_icon(&ic[i]);
    }
}

/* ------------------------------------------------------------------ */
/* the wallpaper and icon text preferences changed while we run        */

static const char *const pfile[2] = { "ENV:Sys/WBPattern.prefs", "ENV:Sys/Font.prefs" };
static struct DateStamp pdate[2];

/* TRUE: the file is another one than last time. A file still being written
 * cannot be locked, so it is looked at again on the next call. */
static BOOL prefs_changed(LONG n)
{
    BOOL changed = FALSE;
    BPTR lock = Lock((STRPTR)pfile[n], ACCESS_READ);
    struct FileInfoBlock *fib;
    if (!lock)
        return FALSE;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(lock, fib) && CompareDates(&fib->fib_Date, &pdate[n])) {
            pdate[n] = fib->fib_Date;
            changed = TRUE;
        }
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(lock);
    return changed;
}

static void check_prefs(void)
{
    BOOL wp, font;
    if (lmb)                            /* an icon is being dragged */
        return;
    wp = prefs_changed(0);
    font = prefs_changed(1);
    if (!wp && !font)
        return;
    SetWindowPointer(zdesk, WA_BusyPointer, TRUE, TAG_DONE);
    if (wp) {
        free_wallpaper();
        load_wallpaper();
    }
    if (font) {
        struct TextFont *old = dfont;
        dfont = NULL;
        load_font();
        if (!dfont)
            dfont = old;                /* still set in the window */
        else if (old)
            CloseFont(old);
        desktop_retheme();
    } else
        repaint_all();
    SetWindowPointer(zdesk, WA_Pointer, 0UL, TAG_DONE);
}

/* ------------------------------------------------------------------ */
/* public                                                              */

/* ---- Workbench in a window ----
 * On a new 3.2 Workbench's main window is an ordinary one and would lie
 * over the desktop. Its own menu item Backdrop, asked for through its
 * ARexx port, puts it behind; when the desktop closes it goes back. The
 * item is a switch, so the windows are looked at first. */
struct RxsLib *RexxSysBase;
static struct MsgPort *wbport;
static struct RexxMsg *wbmsg;
static BOOL wbswitched;
static WORD wbtries, wbwait;

/* is there a window of Workbench's own, and none of them a backdrop? */
static BOOL wb_windowed(void)
{
    struct Task *wb = FindTask((STRPTR)"Workbench");
    struct Window *w;
    BOOL any = FALSE, back = FALSE;
    ULONG lock;
    if (!wb)
        return FALSE;
    lock = LockIBase(0);
    for (w = zscr->FirstWindow; w; w = w->NextWindow)
        if (w->UserPort && w->UserPort->mp_SigTask == wb) {
            any = TRUE;
            if (w->Flags & WFLG_BACKDROP)
                back = TRUE;
        }
    UnlockIBase(lock);
    return any && !back;
}

/* the answer to wb_backdrop, if it has come */
static void wb_answer(void)
{
    if (wbmsg && GetMsg(wbport)) {
        DBG("workbench backdrop: %ld", (long)wbmsg->rm_Result1);
        if (wbmsg->rm_Result1 == 0)
            wbswitched = !wbswitched;
        /* its new window took the menus: ours again */
        if (zdesk && wbmsg->rm_Result1 == 0) {
            WindowToFront(zdesk);
            ActivateWindow(zdesk);
        }
        DeleteArgstring((UBYTE *)wbmsg->rm_Args[0]);
        wbmsg->rm_Args[0] = NULL;
        DeleteRexxMsg(wbmsg);
        wbmsg = NULL;
    }
}

static void wb_backdrop(void)
{
    static const char cmd[] = "MENU WINDOW root INVOKE WORKBENCH.BACKDROP";
    struct MsgPort *p;
    if (wbmsg)
        return;
    if (!RexxSysBase && !(RexxSysBase = (struct RxsLib *)OpenLibrary((STRPTR)"rexxsyslib.library", 36)))
        return;
    if (!wbport && !(wbport = CreateMsgPort()))
        return;
    if (!(wbmsg = CreateRexxMsg(wbport, NULL, NULL)))
        return;
    if ((wbmsg->rm_Args[0] = (STRPTR)CreateArgstring((STRPTR)cmd, sizeof(cmd) - 1))) {
        wbmsg->rm_Action = RXCOMM;
        Forbid();
        if ((p = FindPort((STRPTR)"WORKBENCH")))
            PutMsg(p, (struct Message *)wbmsg);
        Permit();
        if (p)
            return;
        DeleteArgstring((UBYTE *)wbmsg->rm_Args[0]);
        wbmsg->rm_Args[0] = NULL;
    }
    DeleteRexxMsg(wbmsg);
    wbmsg = NULL;
}

/* every tick; Workbench opens its window some time after we start */
static void wb_check(void)
{
    wb_answer();
    if (wbmsg || wbtries >= 5 || !wb_windowed()) {
        wbwait = 0;
        return;
    }
    if (++wbwait < 2)                   /* not while it is just changing */
        return;
    wbwait = 0;
    wbtries++;
    wb_backdrop();
}

/* the desktop closes: Workbench's window as it was */
static void wb_restore(void)
{
    if (wbmsg) {
        WaitPort(wbport);
        wb_answer();
    }
    if (wbswitched && !wb_windowed()) {
        wb_backdrop();
        if (wbmsg) {
            WaitPort(wbport);
            wb_answer();
        }
    }
    wbswitched = FALSE;
    wbtries = wbwait = 0;
    if (wbport)
        DeleteMsgPort(wbport);
    wbport = NULL;
    if (RexxSysBase)
        CloseLibrary((struct Library *)RexxSysBase);
    RexxSysBase = NULL;
}

BOOL desktop_open(void)
{
    if (zdesk)
        return TRUE;
    if (!zscr)
        return FALSE;
    zdesk = OpenWindowTags(NULL,
        WA_PubScreen, (ULONG)zscr,
        WA_Left, 0,
        WA_Top, zscr->BarHeight + 1,
        WA_Width, zscr->Width,
        WA_Height, zscr->Height - zscr->BarHeight - 1,
        WA_Backdrop, TRUE,
        WA_Borderless, TRUE,
        WA_SimpleRefresh, TRUE,
        WA_NewLookMenus, TRUE,
        WA_ReportMouse, TRUE,
        WA_RMBTrap, TRUE,           /* right button: our menus (see rmb_track) */
        WA_Activate, TRUE,
        WA_ScreenTitle, (ULONG)"Zorro " ZORRO_VERSION " Desktop",
        WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY | IDCMP_MENUPICK |
                  IDCMP_REFRESHWINDOW | IDCMP_DISKINSERTED | IDCMP_DISKREMOVED | IDCMP_ACTIVEWINDOW,
        TAG_DONE);
    if (!zdesk)
        return FALSE;
    if ((dvi = visual_info(zscr)))
        build_menus();
    prefs_changed(0);                   /* remember the dates */
    prefs_changed(1);
    load_font();
    load_wallpaper();
    reload(FALSE);
    repaint_all();
    DBG("desktop open: %d icons", nic);
    return TRUE;
}

void desktop_close(void)
{
    LONG i;
    if (!zdesk)
        return;
    ClearMenuStrip(zdesk);
    wbp_adopt_end();                    /* it is one of its probes */
    CloseWindow(zdesk);
    zdesk = NULL;
    wb_restore();
    if (dmenus) FreeMenus(dmenus);
    if (dvi) FreeVisualInfo(dvi);
    if (dynmenu) FreeVec(dynmenu);
    dynmenu = NULL;
    dmenus = NULL;
    programs_free();
    dvi = NULL;
    for (i = 0; i < nic; i++)
        free_icon(&ic[i]);
    if (ic) FreeVec(ic);
    ic = NULL;
    nic = 0;
    free_wallpaper();
    if (dfont) CloseFont(dfont);
    dfont = NULL;
}

/* while one of our windows waits for an answer: what it uncovers is drawn, all else stays in the port */
void desktop_repaint(void)
{
    struct Node *m;
    struct IntuiMessage *im = NULL;
    if (!zdesk)
        return;
    Forbid();
    for (m = zdesk->UserPort->mp_MsgList.lh_Head; m->ln_Succ; m = m->ln_Succ)
        if (((struct IntuiMessage *)m)->Class == IDCMP_REFRESHWINDOW && ((struct IntuiMessage *)m)->IDCMPWindow == zdesk) {
            im = (struct IntuiMessage *)m;
            Remove(m);
            break;
        }
    Permit();
    if (im) {
        ReplyMsg((struct Message *)im);
        handle_refresh();
    }
}

ULONG desktop_sigmask(void)
{
    return zdesk ? 1UL << zdesk->UserPort->mp_SigBit : 0;
}

/* programs added or removed AppIcons or Tools menu items */
void desktop_apps_changed(void)
{
    if (!zdesk)
        return;
    build_menus();
    reload(TRUE);
}

/* Workbench may open its backdrop window again (after a Prefs change):
 * stay in front of it */
void desktop_tick(void)
{
    static char title[128];
    static BOOL showing;
    struct Layer *l;
    BOOL behind = FALSE;
    if (!zdesk)
        return;
    if (wpdone && !lmb && wp_take())
        repaint_all();
    if (dmenus_stale)
        build_menus();
    /* copies started from the desktop: progress in the screen title */
    if ((zjob || zwaiting) && fileops_progress(title, sizeof(title))) {
        SetWindowTitles(zdesk, (UBYTE *)~0, (UBYTE *)title);
        showing = TRUE;
    } else if (showing) {
        SetWindowTitles(zdesk, (UBYTE *)~0, (UBYTE *)"Zorro " ZORRO_VERSION " Desktop");
        showing = FALSE;
    }
    /* nothing active (after start, or a window closed): the desktop, so
     * the right button over it works at once, as elsewhere */
    if (!IntuitionBase->ActiveWindow && IntuitionBase->FirstScreen == zscr)
        ActivateWindow(zdesk);
    /* above Workbench's own backdrop window, but not above backdrop
     * windows of other programs (ZorroMeter sits on the desktop) */
    {
        struct Task *wb = FindTask((STRPTR)"Workbench");
        LockLayerInfo(&zscr->LayerInfo);
        for (l = zdesk->WLayer->front; l; l = l->front) {
            struct Window *w = (struct Window *)l->Window;
            /* no window: the screen's own title bar, which the menus bring
             * to the front; it covers nothing of ours */
            if ((l->Flags & LAYERBACKDROP) && w &&
                (!w->UserPort || !wb || w->UserPort->mp_SigTask == wb)) {
                behind = TRUE;
                break;
            }
        }
        UnlockLayerInfo(&zscr->LayerInfo);
    }
    if (behind) {
        DBG("desktop: back to front");
        WindowToFront(zdesk);
    }
    wb_check();
    check_prefs();
}

void desktop_retheme(void)
{
    LONG i;
    if (!zdesk)
        return;
    for (i = 0; i < nic; i++)
        measure(&ic[i]);
    place_all(TRUE);                    /* sizes changed: no overlaps */
    repaint_all();
}

void desktop_update(void)
{
    if (zdesk)
        reload(TRUE);
}

/* FALSE: the user closed the desktop */
BOOL desktop_handle(void)
{
    struct IntuiMessage *im;
    BOOL keep = TRUE;
    if (!zdesk)
        return TRUE;
    while (keep && (im = (struct IntuiMessage *)GetMsg(zdesk->UserPort))) {
        ULONG cl = im->Class, secs = im->Seconds, mics = im->Micros;
        UWORD code = im->Code, qual = im->Qualifier;
        WORD x = im->MouseX, y = im->MouseY;
        ReplyMsg((struct Message *)im);
        switch (cl) {
        case IDCMP_REFRESHWINDOW:
            handle_refresh();
            break;
        case IDCMP_MOUSEBUTTONS:
            if (code == SELECTDOWN)
                mouse_down(x, y, qual, secs, mics);
            else if (code == SELECTUP)
                mouse_up();
            else if (code == MENUDOWN && !lmb) {
                keep = icon_menu(x, y);
                if (zdesk)
                    rmb_track(zdesk->MouseX, zdesk->MouseY);
            }
            break;
        case IDCMP_MOUSEMOVE:
            mouse_move(x, y);
            rmb_track(x, y);
            break;
        case IDCMP_MENUPICK: {
            UWORD num = code;
            ULONG gen = dmenus_gen;
            /* the command may make the menus again: then the rest is gone */
            while (keep && num != MENUNULL && zdesk && gen == dmenus_gen) {
                struct MenuItem *it = ItemAddress(dmenus, num);
                if (!it)
                    break;
                num = it->NextSelect;
                keep = menu_pick((ULONG)GTMENUITEM_USERDATA(it));
            }
            break;
        }
        case IDCMP_RAWKEY:
            if (code == 0x44 || code == 0x43)       /* Return, Enter */
                open_selected();
            else if (code == 0x45)                  /* Esc */
                select_none(-1);
            break;
        case IDCMP_DISKINSERTED:
        case IDCMP_DISKREMOVED:
            reload(TRUE);
            break;
        case IDCMP_ACTIVEWINDOW:        /* back from the editor, perhaps */
            if (programs_changed())
                dmenus_stale = TRUE;    /* desktop_tick */
            if (tools_changed())
                gui_tools_changed();
            break;
        }
    }
    return keep;
}
