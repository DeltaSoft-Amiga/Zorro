/*
 * Zorro - main window: toolbar, places, panes, status bar, menus, keys.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <libraries/gadtools.h>
#include <devices/inputevent.h>
#include <intuition/sghooks.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/listbrowser.h>
#include <gadgets/button.h>
#include <gadgets/string.h>
#include <images/bevel.h>
#include <reaction/reaction_macros.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <libraries/asl.h>
#include <proto/asl.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/gadtools.h>
#include "visinfo.h"
#include <proto/keymap.h>
#include <proto/utility.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/listbrowser.h>
#include <proto/button.h>
#include <proto/string.h>
#include <proto/input.h>
#include <proto/scroller.h>
#include <gadgets/scroller.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

#include "zorro.h"
#include "utext.h"
#include <gadgets/space.h>
#include <proto/space.h>
#include "desktop.h"
#include "net.h"
#include "icons16.h"
#include "cmd.h"
#include "fileops.h"
#include "wbpatch.h"
#include "ctxmenu.h"
#include <proto/layers.h>
#include <proto/wb.h>
#include <dos/dostags.h>
#include <proto/icon.h>
#include <workbench/workbench.h>
#include <proto/label.h>
#include <images/label.h>

enum {
    GID_BACK = 1, GID_FWD, GID_UP, GID_HOME, GID_REFRESH, GID_PATH,
    GID_SPLIT, GID_VLIST, GID_VGRID, GID_HIDDEN,
    GID_TOOLL, GID_TOOLR, GID_STATUS, GID_ROOT, GID_MAIN, GID_PANES,
    GID_LB0 = 50, GID_LB1, GID_HDR0 = 60, GID_HDR1,
    GID_GRID0 = 70, GID_GRID1, GID_GSCR0 = 80, GID_GSCR1,
    GID_TAB0 = 90, GID_TAB1,
    GID_FSTR0 = 110, GID_FSTR1, GID_FSRCH0, GID_FSRCH1, GID_FCLOSE0, GID_FCLOSE1, GID_FTEXT0, GID_FTEXT1,
    GID_PLACES = 100
};

struct Screen   *zscr;
struct DrawInfo *zdri;

/* the windows; zcur is the one being worked on. With none open it points
 * to an empty one, so nothing needs to check for NULL. */
static ZWinCtx  nowin;
ZWinCtx        *zcur = &nowin;
ZWinCtx        *zwins;

static APTR    vi;

/* what each window has of its own */
struct GuiWin {
    Object *root, *mainrow, *rightgrp, *panesgrp, *pathstr, *statusbtn;
    Object *tools[2];           /* the buttons left and right of the path */
    struct Menu *menus;
    char    wintitle[ZPATH_MAX + 16];
    char    pathshown[ZPATH_MAX + 16];
    char    statustxt[256];
    ULONG   flash_until;
    char    hdrtxt[ZPANES][ZPATH_MAX + 8];
    Object *hdrimg[ZPANES];             /* the path, when the system's font cannot write it */
    int     busy;
    /* typeahead */
    char    tabuf[32];
    ULONG   talast;
    struct ColumnInfo cols[ZPANES][6];
    LONG    lbname[ZPANES];     /* name column width (see fit_columns) */
    LONG    lbgw[ZPANES];       /* pane width it was computed for */
    Pane   *dragsrc;            /* files being dragged out of this pane */
    struct MsgPort *appport;    /* iconified: the AppIcon's messages */
    WORD    zoombox[4];         /* the zoom gadget's other box: the whole screen */
    struct DiskObject *appicon;
};
static struct GuiWin nogui;
#define G ((struct GuiWin *)(zcur->gui ? zcur->gui : &nogui))
static Pane *pane_under_mouse(void);
static void wheel_scroll(Pane *p, LONG d);
static void wheel_side(Pane *p, LONG d);
static void icon_zoom(int dir);
static void show_info(Pane *p);
static void info_path(const char *path);
static void add_bookmark(const char *path);
static void show_help(void);


/* per-pane column layout (the listbrowser updates widths when dragged) */
static struct ColumnInfo colsrc[] = {
    { 22,  (STRPTR)"",      CIF_FIXED },
    { 50,  (STRPTR)"Name",  CIF_WEIGHTED | CIF_DRAGGABLE | CIF_SORTABLE },
    { 70,  (STRPTR)"Size",  CIF_FIXED | CIF_DRAGGABLE | CIF_SORTABLE | CIF_RIGHT },
    { 80,  (STRPTR)"Type",  CIF_FIXED | CIF_DRAGGABLE | CIF_SORTABLE },
    { 130, (STRPTR)"Modified", CIF_FIXED | CIF_DRAGGABLE | CIF_SORTABLE },
    { -1,  (STRPTR)~0, -1 }
};

/* fixed column widths from the screen font, so nothing gets clipped */
static void measure_columns(void)
{
    struct RastPort rp;
    static const char *samples[3][3] = {
        { "999.9 MB", "Size", NULL },
        { "Disk image", "Document", "Program" },
        { "2026-12-31 23:59", "Yesterday 23:59", "Modified" },
    };
    int c, i;
    InitRastPort(&rp);
    SetFont(&rp, zscr->RastPort.Font);
    for (c = 0; c < 3; c++) {
        WORD w = 0;
        for (i = 0; i < 3 && samples[c][i]; i++) {
            WORD l = TextLength(&rp, (STRPTR)samples[c][i], strlen(samples[c][i]));
            if (l > w) w = l;
        }
        colsrc[2 + c].ci_Width = w + (zcompact ? 14 : 28);
    }
}

/* ------------------------------------------------------------------ */
/* menus                                                                 */

static struct NewMenu newmenu[] = {
    { NM_TITLE, (STRPTR)"Project",           0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"New Window",        0, 0, 0, (APTR)CMD_NEWWINDOW },
    {  NM_ITEM, (STRPTR)"New Tab",          (STRPTR)"T", 0, 0, (APTR)CMD_NEWTAB },
    {  NM_ITEM, (STRPTR)"Close Tab  Ctrl+W", 0, 0, 0, (APTR)CMD_CLOSETAB },
    {  NM_ITEM, (STRPTR)"Open",              0, 0, 0, (APTR)CMD_OPEN },
    {  NM_ITEM, (STRPTR)"Open with Workbench  Shift+Enter", 0, 0, 0, (APTR)CMD_OPENWB },
    {  NM_ITEM, (STRPTR)"Open With...",      0, 0, 0, (APTR)CMD_OPENWITH },
    {  NM_ITEM, (STRPTR)"Leave Out on Desktop", 0, 0, 0, (APTR)CMD_LEAVEOUT },
    {  NM_ITEM, (STRPTR)"Information...  Alt+Enter", 0, 0, 0, (APTR)CMD_INFO },
    {  NM_ITEM, (STRPTR)"Open Location...", (STRPTR)"L", 0, 0, (APTR)CMD_LOCATION },
    {  NM_ITEM, (STRPTR)"Web Browser",       0, 0, 0, (APTR)CMD_WEBBROWSER },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"All Commands...  Ctrl+Shift+P", 0, 0, 0, (APTR)CMD_PALETTE },
    {  NM_ITEM, (STRPTR)"Edit Open With Rules...", 0, 0, 0, (APTR)CMD_EDITOPENWITH },
    {  NM_ITEM, (STRPTR)"Reopen Windows at Start", 0, CHECKIT | MENUTOGGLE, 0, (APTR)CMD_SESSION },
    {  NM_ITEM, (STRPTR)"Manual...  Help",    0, 0, 0, (APTR)CMD_HELP },
    {  NM_ITEM, (STRPTR)"Requirements...",    0, 0, 0, (APTR)CMD_REQS },
    {  NM_ITEM, (STRPTR)"Check for New Version...", 0, 0, 0, (APTR)CMD_NEWVERSION },
    {  NM_ITEM, (STRPTR)"About Zorro...",    0, 0, 0, (APTR)CMD_ABOUT },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Quit",             (STRPTR)"Q", 0, 0, (APTR)CMD_QUIT },
    { NM_TITLE, (STRPTR)"Edit",              0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Undo",             (STRPTR)"Z", 0, 0, (APTR)CMD_UNDO },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Cut",              (STRPTR)"X", 0, 0, (APTR)CMD_CUT },
    {  NM_ITEM, (STRPTR)"Copy",             (STRPTR)"C", 0, 0, (APTR)CMD_COPY },
    {  NM_ITEM, (STRPTR)"Paste",            (STRPTR)"V", 0, 0, (APTR)CMD_PASTE },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Copy to Other Pane  Shift+F5", 0, 0, 0, (APTR)CMD_COPY_OTHER },
    {  NM_ITEM, (STRPTR)"Move to Other Pane  Shift+F6", 0, 0, 0, (APTR)CMD_MOVE_OTHER },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Compare and Sync Folders...", 0, 0, 0, (APTR)CMD_COMPARE },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Rename...  F2",      0, 0, 0, (APTR)CMD_RENAME },
    {  NM_ITEM, (STRPTR)"Move to Trash  Del", 0, 0, 0, (APTR)CMD_TRASH },
    {  NM_ITEM, (STRPTR)"Delete...  Shift+Del", 0, 0, 0, (APTR)CMD_DELETE },
    {  NM_ITEM, (STRPTR)"New Folder...",    (STRPTR)"N", 0, 0, (APTR)CMD_MKDIR },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Extract Here",      0, 0, 0, (APTR)CMD_EXTRACT },
    {  NM_ITEM, (STRPTR)"Compress...",       0, 0, 0, (APTR)CMD_COMPRESS },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Select All",       (STRPTR)"A", 0, 0, (APTR)CMD_SELALL },
    {  NM_ITEM, (STRPTR)"Select None",       0, 0, 0, (APTR)CMD_SELNONE },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Find...  Ctrl+F",  (STRPTR)"F", 0, 0, (APTR)CMD_FIND },
    { NM_TITLE, (STRPTR)"View",              0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Reload",           (STRPTR)"R", 0, 0, (APTR)CMD_REFRESH },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Preview Panel",    (STRPTR)"P", CHECKIT | MENUTOGGLE, 0, (APTR)CMD_PREVIEW },
    {  NM_ITEM, (STRPTR)"Show Icon Files",  (STRPTR)"H", CHECKIT | MENUTOGGLE, 0, (APTR)CMD_TOGGLEINFO },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Single Pane",       0, CHECKIT | CHECKED, 6 | 8, (APTR)CMD_UNSPLIT },
    {  NM_ITEM, (STRPTR)"Split Side by Side",0, CHECKIT, 5 | 16, (APTR)CMD_SPLITV },
    {  NM_ITEM, (STRPTR)"Split Top/Bottom",  0, CHECKIT, 3 | 8 << 1, (APTR)CMD_SPLITH },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Sort by",           0, 0, 0, 0 },
    {   NM_SUB, (STRPTR)"Name",              0, 0, 0, (APTR)CMD_SORT_NAME },
    {   NM_SUB, (STRPTR)"Size",              0, 0, 0, (APTR)CMD_SORT_SIZE },
    {   NM_SUB, (STRPTR)"Type",              0, 0, 0, (APTR)CMD_SORT_TYPE },
    {   NM_SUB, (STRPTR)"Date",              0, 0, 0, (APTR)CMD_SORT_DATE },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"as List      Ctrl+1", 0, 0, 0, (APTR)CMD_VIEW_LIST },
    {  NM_ITEM, (STRPTR)"as Icons     Ctrl+2", 0, 0, 0, (APTR)CMD_VIEW_ICONS },
    {  NM_ITEM, (STRPTR)"Icon Size",         0, 0, 0, 0 },
    {   NM_SUB, (STRPTR)"Larger   Ctrl++",   0, 0, 0, (APTR)CMD_ICONS_LARGER },
    {   NM_SUB, (STRPTR)"Smaller  Ctrl+-",   0, 0, 0, (APTR)CMD_ICONS_SMALLER },
    {   NM_SUB, (STRPTR)"Normal   Ctrl+0",   0, 0, 0, (APTR)CMD_ICONS_NORMAL },
    {  NM_ITEM, (STRPTR)"Images as Small Pictures", 0, CHECKIT | MENUTOGGLE, 0, (APTR)CMD_THUMBS },
    {  NM_ITEM, (STRPTR)"Icon Theme",        0, 0, 0, 0 },
    {   NM_SUB, (STRPTR)"Amiga Icons",       0, CHECKIT, 0, (APTR)CMD_THEME0 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME1 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME2 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME3 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME4 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME5 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME6 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME7 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME8 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME9 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME10 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME11 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME12 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME13 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME14 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME15 },
    {   NM_SUB, (STRPTR)"-",                 0, CHECKIT, 0, (APTR)CMD_THEME16 },
    {   NM_SUB, NM_BARLABEL,                 0, 0, 0, 0 },
    {   NM_SUB, (STRPTR)"Install...",        0, 0, 0, (APTR)CMD_INSTALLTHEME },
    {   NM_SUB, (STRPTR)"Manage...",         0, 0, 0, (APTR)CMD_THEMES },
    { NM_TITLE, (STRPTR)"Go",                0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Back",              0, 0, 0, (APTR)CMD_BACK },
    {  NM_ITEM, (STRPTR)"Forward",           0, 0, 0, (APTR)CMD_FWD },
    {  NM_ITEM, (STRPTR)"Parent Folder",     0, 0, 0, (APTR)CMD_PARENT },
    {  NM_ITEM, (STRPTR)"System",            0, 0, 0, (APTR)CMD_HOME },
    {  NM_ITEM, (STRPTR)"Add Bookmark",     (STRPTR)"D", 0, 0, (APTR)CMD_BOOKMARK },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Other Pane",        0, 0, 0, (APTR)CMD_SWITCHPANE },
    {  NM_ITEM, (STRPTR)"Next Tab  Ctrl+Tab", 0, 0, 0, (APTR)CMD_NEXTTAB },
    {  NM_ITEM, (STRPTR)"Previous Tab  Ctrl+Shift+Tab", 0, 0, 0, (APTR)CMD_PREVTAB },
    {  NM_ITEM, NM_BARLABEL,                 0, 0, 0, 0 },
    {  NM_ITEM, (STRPTR)"Connect to Server...", (STRPTR)"K", 0, 0, (APTR)CMD_CONNECT },
    {  NM_END,  0, 0, 0, 0, 0 }
};

#define UCMD_MAX   32           /* the user's commands in the menu bar */
#define NEWMENUS   (sizeof(newmenu) / sizeof(newmenu[0]))

/* the part of a label before the "/": "Convert/To JPEG" -> "Convert",
 * *item: the rest. FALSE: a plain item */
static BOOL label_split(const char *label, char *group, ULONG glen, const char **item)
{
    const char *s = strchr(label, '/');
    *item = label;
    if (!s || s == label || !s[1])
        return FALSE;
    xstrlcpy(group, label, (ULONG)(s - label) + 1 < glen ? (LONG)(s - label) + 1 : (LONG)glen);
    *item = s + 1;
    return TRUE;
}

/* the menu bar: the table above, and a Commands menu with the user's own
 * items ([menu] in the Open With rules) */
static struct Menu *make_menus(void)
{
    static struct NewMenu nm[NEWMENUS + 2 * UCMD_MAX + 4];
    static char text[UCMD_MAX][64], group[UCMD_MAX][40];
    struct Menu *m;
    const char *l, *item;
    int k = NEWMENUS - 1, i, j, rule[UCMD_MAX], n = 0;
    BOOL ingroup[UCMD_MAX], used[UCMD_MAX];

    memset(nm, 0, sizeof(nm));
    memcpy(nm, newmenu, sizeof(newmenu));
    while (n < UCMD_MAX && (l = openwith_menu(n, &rule[n]))) {
        ingroup[n] = label_split(l, group[n], sizeof(group[n]), &item);
        xstrlcpy(text[n], item, sizeof(text[n]));
        used[n] = FALSE;
        n++;
    }
#define MENU(t, l, c) do { nm[k].nm_Type = (t); nm[k].nm_Label = (STRPTR)(l); \
                           nm[k].nm_UserData = (APTR)(c); k++; } while (0)
    MENU(NM_TITLE, "Commands", 0);
    for (i = 0; i < n; i++) {
        if (used[i])
            continue;
        if (!ingroup[i]) {
            MENU(NM_ITEM, text[i], CMD_USER0 + rule[i]);
            continue;
        }
        /* a group: its items, wherever they are in the file */
        MENU(NM_ITEM, group[i], 0);
        for (j = i; j < n; j++)
            if (ingroup[j] && !used[j] && !Stricmp((STRPTR)group[i], (STRPTR)group[j])) {
                MENU(NM_SUB, text[j], CMD_USER0 + rule[j]);
                used[j] = TRUE;
            }
    }
    if (n)
        MENU(NM_ITEM, NM_BARLABEL, 0);
    MENU(NM_ITEM, "Edit Commands...", CMD_EDITOPENWITH);
#undef MENU
    nm[k].nm_Type = NM_END;
    if ((m = CreateMenus(nm, GTMN_FrontPen, 0, TAG_DONE)) &&
        !LayoutMenus(m, vi, GTMN_NewLookMenus, TRUE, TAG_DONE)) {
        FreeMenus(m);
        m = NULL;
    }
    return m;
}

/* the split items are a mutually exclusive group (items 5..7 of View) */
static void fix_mutex(void)
{
    struct NewMenu *nm, *v[3];
    int item = -1, pos[3], k = 0, i;
    /* the three split items exclude each other: find their positions
     * within their menu */
    for (nm = newmenu; nm->nm_Type != NM_END; nm++) {
        ULONG c = (ULONG)nm->nm_UserData;
        if (nm->nm_Type == NM_TITLE)
            item = -1;
        else if (nm->nm_Type == NM_ITEM)
            item++;
        if (nm->nm_Type == NM_ITEM && k < 3 &&
            (c == CMD_UNSPLIT || c == CMD_SPLITV || c == CMD_SPLITH)) {
            v[k] = nm;
            pos[k++] = item;
        }
    }
    for (i = 0; i < k; i++)
        v[i]->nm_MutualExclude = ((1 << pos[0]) | (1 << pos[1]) | (1 << pos[2])) & ~(1 << pos[i]);
}

/* the Icon Theme sub-menu: Amiga Icons and the themes found */
static char themenames[ZTHEMES][32];
static int nthemes;

static void fix_themes(void)
{
    struct NewMenu *nm;
    int k = 0;
    nthemes = theme_list(themenames, ZTHEMES);
    for (nm = newmenu; nm->nm_Type != NM_END; nm++) {
        ULONG c = (ULONG)nm->nm_UserData;
        if (nm->nm_Type != NM_SUB || c < CMD_THEME0 || c > CMD_THEME0 + ZTHEMES)
            continue;
        k = c - CMD_THEME0;
        nm->nm_MutualExclude = ((1 << (ZTHEMES + 1)) - 1) & ~(1 << k);
        nm->nm_Flags = CHECKIT | ((k == 0 && !ztheme[0]) ||
                       (k > 0 && k <= nthemes && !Stricmp((STRPTR)ztheme, (STRPTR)themenames[k - 1])) ? CHECKED : 0);
        if (k > 0) {
            if (k <= nthemes) {
                nm->nm_Label = (STRPTR)themenames[k - 1];
                nm->nm_Type = NM_SUB;
            } else
                nm->nm_Type = NM_SUB | NM_IGNORE;
        }
    }
}

static struct MenuItem *find_item(ULONG cmd)
{
    struct Menu *m;
    struct MenuItem *it;
    for (m = G->menus; m; m = m->NextMenu)
        for (it = m->FirstItem; it; it = it->NextItem) {
            struct MenuItem *sub;
            if ((ULONG)GTMENUITEM_USERDATA(it) == cmd)
                return it;
            for (sub = it->SubItem; sub; sub = sub->NextItem)
                if ((ULONG)GTMENUITEM_USERDATA(sub) == cmd)
                    return sub;
        }
    return NULL;
}

static void menu_check(ULONG cmd, BOOL on)
{
    struct MenuItem *it = find_item(cmd);
    if (!it)
        return;
    if (zwin) ClearMenuStrip(zwin);
    if (on) it->Flags |= CHECKED; else it->Flags &= ~CHECKED;
    if (zwin) ResetMenuStrip(zwin, G->menus);
}

/* ------------------------------------------------------------------ */
/* building blocks                                                     */

/* shown by window.class when the pointer rests on a gadget */
static struct HintInfo hints[] = {
    { GID_TOOLL, GID_BACK, (STRPTR)"Back (Alt+Left)", 0 },
    { GID_TOOLL, GID_FWD, (STRPTR)"Forward (Alt+Right)", 0 },
    { GID_TOOLL, GID_UP, (STRPTR)"Parent folder (Alt+Up)", 0 },
    { GID_TOOLL, GID_HOME, (STRPTR)"System (Alt+Home)", 0 },
    { GID_TOOLL, GID_REFRESH, (STRPTR)"Reload (F5)", 0 },
    { GID_TOOLR, GID_SPLIT, (STRPTR)"Split view (F3)", 0 },
    { GID_TOOLR, GID_VLIST, (STRPTR)"List view (Ctrl+1)", 0 },
    { GID_TOOLR, GID_VGRID, (STRPTR)"Icon view (Ctrl+2)", 0 },
    { GID_TOOLR, GID_HIDDEN, (STRPTR)"Show icon files (Ctrl+H)", 0 },
    { GID_PATH, -1, (STRPTR)"The folder shown; type another and press Return (Ctrl+L)", 0 },
    { GID_FSTR0, -1, (STRPTR)"Show only names with this text", 0 },
    { GID_FSTR1, -1, (STRPTR)"Show only names with this text", 0 },
    { GID_FTEXT0, -1, (STRPTR)"Find files with these words in them (Return starts)", 0 },
    { GID_FTEXT1, -1, (STRPTR)"Find files with these words in them (Return starts)", 0 },
    { GID_FSRCH0, -1, (STRPTR)"Look in the subfolders too", 0 },
    { GID_FSRCH1, -1, (STRPTR)"Look in the subfolders too", 0 },
    { GID_FCLOSE0, -1, (STRPTR)"Close the filter (Esc)", 0 },
    { GID_FCLOSE1, -1, (STRPTR)"Close the filter (Esc)", 0 },
    { -1, -1, NULL, 0 }
};

static const ZTool tools_left[] = {
    { GID_BACK, ZI_TB_BACK }, { GID_FWD, ZI_TB_FORWARD }, { GID_UP, ZI_TB_UP },
    { GID_HOME, ZI_TB_HOME }, { GID_REFRESH, ZI_TB_REFRESH }, { 0 }
};
static const ZTool tools_right[] = {
    { GID_SPLIT, ZI_TB_SPLIT }, { GID_VLIST, ZI_TB_LIST }, { GID_VGRID, ZI_TB_GRID },
    { GID_HIDDEN, ZI_TB_HIDDEN }, { 0 }
};

/* a 3.2 listbrowser wider than its place that is made with an empty list
 * shows no titles but the last, whatever comes later: it starts with a list
 * of one empty row, and blank_off() gives it the real one when laid out */
static struct List blanks;

static struct List *start_list(Pane *p)
{
    struct Node *n;
    if (p->lbnodes.lh_Head->ln_Succ)
        return &p->lbnodes;
    if (!blanks.lh_Head)
        NewList(&blanks);
    if (!blanks.lh_Head->ln_Succ && (n = AllocListBrowserNode(5, TAG_DONE)))
        AddTail(&blanks, n);
    return &blanks;
}

static void blank_off(void)
{
    int i;
    for (i = 0; i < ZPANES; i++)
        if (zpane[i].lb && !zpane[i].lbnodes.lh_Head->ln_Succ)
            pane_attach(&zpane[i]);
}

static Object *make_lb(int i)
{
    Pane *p = &zpane[i];
    LONG virt, gw;
    memcpy(G->cols[i], colsrc, sizeof(colsrc));
    G->cols[i][1].ci_Flags = CIF_FIXED | CIF_DRAGGABLE | CIF_SORTABLE;
    G->cols[i][1].ci_Width = G->lbname[i];
    virt = 22 + G->lbname[i] + G->cols[i][2].ci_Width + G->cols[i][3].ci_Width + G->cols[i][4].ci_Width;
    /* only scroll sideways when the columns do not fit */
    gw = G->lbgw[i];
    if (gw && virt <= gw - 34)
        virt = 0;
    p->lb = dnd_listbrowser(p,
        LISTBROWSER_VirtualWidth, virt,
        GA_ID, GID_LB0 + i,
        GA_RelVerify, TRUE,
        GA_Immediate, TRUE,
        LISTBROWSER_ColumnInfo, (ULONG)G->cols[i],
        LISTBROWSER_ColumnTitles, TRUE,
        LISTBROWSER_TitleClickable, TRUE,
        LISTBROWSER_SortColumn, p->sortby + 1,
        LISTBROWSER_Labels, (ULONG)start_list(p),
        LISTBROWSER_MultiSelect, TRUE,
        LISTBROWSER_ShowSelected, TRUE,
        LISTBROWSER_Striping, LBS_ROWS,
        LISTBROWSER_AutoWheel, TRUE,
        LISTBROWSER_HorizontalProp, TRUE,
        LISTBROWSER_Spacing, 1,
        TAG_DONE);
    return p->lb;
}

static Object *make_view(int i)
{
    Pane *p = &zpane[i];
    Object *o;
    if (p->view != VIEW_ICONS)
        return make_lb(i);
    p->lb = NULL;
    if (!(p->grid = grid_create(p, GID_GRID0 + i))) {
        p->view = VIEW_LIST;
        return make_lb(i);
    }
    o = HLayoutObject,
        LAYOUT_SpaceInner, FALSE,
        LAYOUT_AddChild, p->grid,
        CHILD_MinWidth, 100,
        CHILD_MinHeight, 80,
        LAYOUT_AddChild, p->gscroll = ScrollerObject,
            GA_ID, GID_GSCR0 + i,
            GA_RelVerify, TRUE,
            GA_Immediate, TRUE,
            SCROLLER_Orientation, SORIENT_VERT,
            SCROLLER_Arrows, TRUE,
        End,
        CHILD_WeightedWidth, 0,
    End;
    grid_reload(p, FALSE);
    return o;
}

/* the active pane's header is filled with the selection colour */
static ULONG hdr_pen(int i, BOOL text)
{
    BOOL on = i == zactive;
    if (!zdri)
        return text ? 1 : 0;
    return zdri->dri_Pens[text ? (on ? FILLTEXTPEN : TEXTPEN) : (on ? FILLPEN : BACKGROUNDPEN)];
}

static void set_header(int i)
{
    Pane *p = &zpane[i];
    BOOL wide = ut_wide(p->path, strlen(p->path));
    if (!p->header)
        return;
    snprintf(G->hdrtxt[i], sizeof(G->hdrtxt[i]), "%s %s", i == zactive && !wide ? "\273" : wide ? "" : " ", p->path);
    if (wide && !G->hdrimg[i])
        G->hdrimg[i] = name_image();
    wide = wide && G->hdrimg[i];
    if (wide)
        name_image_set(G->hdrimg[i], G->hdrtxt[i], ((struct Gadget *)p->header)->Width - 12, hdr_pen(i, TRUE), i == zactive);
    SetGadgetAttrs((struct Gadget *)p->header, zwin, NULL,
                   GA_Text, (ULONG)(wide ? "" : G->hdrtxt[i]),
                   BUTTON_RenderImage, (ULONG)(wide ? G->hdrimg[i] : NULL),
                   BUTTON_SoftStyle, i == zactive ? FSF_BOLD : FS_NORMAL,
                   BUTTON_BackgroundPen, hdr_pen(i, FALSE),
                   BUTTON_TextPen, hdr_pen(i, TRUE),
                   TAG_DONE);
}

/* the tab bar of a pane: only when it has more than one tab */
static Object *make_tabbar(int i)
{
    Pane *p = &zpane[i];
    return p->tabbar = p->ntabs < 2 ? NULL : tabbar_create(p, GID_TAB0 + i);
}

/* the filter bar below a pane (Ctrl+F): a text for the names, and words to
 * find inside the files. In a narrow pane it takes two rows */
static Object *make_filterbar(int i)
{
    Pane *p = &zpane[i];
    BOOL two = G->lbgw[i] && G->lbgw[i] < 480;
    Object *names, *inside;
    p->fstr = p->ftext = NULL;
    if (!p->fshow)
        return NULL;
    if (!p->inside[0] && p->virt == VIRT_SEARCH)
        search_text(p->path, p->inside, sizeof(p->inside));
    names = HLayoutObject,
        LAYOUT_SpaceOuter, FALSE,
        LAYOUT_AddChild, p->fstr = StringObject,
            GA_ID, GID_FSTR0 + i,
            GA_RelVerify, TRUE,
            STRINGA_MaxChars, sizeof(p->filter) - 1,
            STRINGA_TextVal, (ULONG)p->filter,
        End,
        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Filter", End,
        LAYOUT_AddChild, ButtonObject,
            GA_ID, GID_FSRCH0 + i,
            GA_RelVerify, TRUE,
            GA_Text, (ULONG)(two ? "Search" : "Search Subfolders"),
        End,
        CHILD_WeightedWidth, 0,
        LAYOUT_AddChild, ButtonObject,
            GA_ID, GID_FCLOSE0 + i,
            GA_RelVerify, TRUE,
            GA_Text, (ULONG)" X ",
        End,
        CHILD_WeightedWidth, 0,
    End;
    inside = HLayoutObject,
        LAYOUT_SpaceOuter, FALSE,
        LAYOUT_AddChild, p->ftext = StringObject,
            GA_ID, GID_FTEXT0 + i,
            GA_RelVerify, TRUE,
            STRINGA_MaxChars, sizeof(p->inside) - 1,
            STRINGA_TextVal, (ULONG)p->inside,
        End,
        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Text in files", End,
    End;
    return LayoutObject,
        LAYOUT_Orientation, two ? LAYOUT_ORIENT_VERT : LAYOUT_ORIENT_HORIZ,
        LAYOUT_SpaceOuter, FALSE,
        LAYOUT_AddChild, two ? names : inside,
        CHILD_WeightedHeight, 0,
        CHILD_WeightedWidth, two ? 100 : 40,
        LAYOUT_AddChild, two ? inside : names,
        CHILD_WeightedHeight, 0,
        CHILD_WeightedWidth, two ? 100 : 60,
    End;
}

static Object *make_panegroup(int i)
{
    Pane *p = &zpane[i];
    Object *tb = make_tabbar(i), *fb = make_filterbar(i);
    if (zsplit == SPLIT_NONE) {
        p->header = NULL;
        p->tabgrp = NULL;
        if (!tb && !fb)
            return make_view(i);
        return p->tabgrp = VLayoutObject,
            LAYOUT_SpaceInner, FALSE,
            tb ? LAYOUT_AddChild : TAG_IGNORE, (ULONG)tb,
            tb ? CHILD_WeightedHeight : TAG_IGNORE, 0,
            LAYOUT_AddChild, make_view(i),
            fb ? LAYOUT_AddChild : TAG_IGNORE, (ULONG)fb,
            fb ? CHILD_WeightedHeight : TAG_IGNORE, 0,
        End;
    }
    snprintf(G->hdrtxt[i], sizeof(G->hdrtxt[i]), "%s %s", i == zactive ? "\273" : " ", p->path);
    return p->tabgrp = VLayoutObject,
        LAYOUT_SpaceInner, FALSE,
        LAYOUT_AddChild, p->header = ButtonObject,
            GA_ID, GID_HDR0 + i,
            GA_RelVerify, TRUE,
            GA_Text, (ULONG)G->hdrtxt[i],
            BUTTON_Justification, BCJ_LEFT,
            BUTTON_BevelStyle, BVS_THIN,
            BUTTON_SoftStyle, i == zactive ? FSF_BOLD : FS_NORMAL,
            BUTTON_BackgroundPen, hdr_pen(i, FALSE),
            BUTTON_TextPen, hdr_pen(i, TRUE),
        End,
        CHILD_WeightedHeight, 0,
        tb ? LAYOUT_AddChild : TAG_IGNORE, (ULONG)tb,
        tb ? CHILD_WeightedHeight : TAG_IGNORE, 0,
        LAYOUT_AddChild, make_view(i),
        fb ? LAYOUT_AddChild : TAG_IGNORE, (ULONG)fb,
        fb ? CHILD_WeightedHeight : TAG_IGNORE, 0,
    End;
}

/* the panes' gadgets are gone, or soon will be: nobody is to talk to them */
static void forget_gadgets(void)
{
    int i;
    for (i = 0; i < ZPANES; i++) {
        zpane[i].lb = NULL;
        zpane[i].grid = NULL;
        zpane[i].gscroll = NULL;
        zpane[i].header = NULL;
        zpane[i].tabbar = NULL;
        zpane[i].tabgrp = NULL;
        zpane[i].fstr = NULL;
        zpane[i].ftext = NULL;
    }
}

static Object *make_panes(void)
{
    forget_gadgets();
    if (zsplit == SPLIT_NONE)
        return G->panesgrp = make_panegroup(zactive);   /* (each group around it costs time) */
    return G->panesgrp = LayoutObject,
        GA_ID, GID_PANES,
        LAYOUT_Orientation, zsplit == SPLIT_VERT ? LAYOUT_ORIENT_HORIZ : LAYOUT_ORIENT_VERT,
        LAYOUT_SpaceOuter, FALSE,
        LAYOUT_AddChild, make_panegroup(0),
        CHILD_WeightBar, TRUE,
        LAYOUT_AddChild, make_panegroup(1),
    End;
}

/* Column layout: when a pane is too narrow for all columns, the name
 * column gets a fixed width (at least half the pane) and the list scrolls
 * sideways. The 3.2 listbrowser only honours widths given at creation, so
 * a change rebuilds the pane gadgets. G->lbname[i] is 0 for "fit to width". */

static LONG name_width(LONG gw)
{
    LONG avail = gw - 22 - 34;              /* icon column, scroller, borders */
    LONG fixed = colsrc[2].ci_Width + colsrc[3].ci_Width + colsrc[4].ci_Width;
    LONG name = avail - fixed;
    if (name < avail / 2)
        name = avail / 2;                   /* narrow: scroll sideways */
    return name < 120 ? 120 : name;
}

/* estimate pane widths before the layout exists */
static void estimate_columns(LONG inner)
{
    LONG w = inner * 8 / 10 - 8;
    int i;
    if (zsplit == SPLIT_VERT)
        w /= 2;
    for (i = 0; i < ZPANES; i++) {
        G->lbname[i] = name_width(w);
        G->lbgw[i] = w;
    }
}

static void rebuild_panes(void);

/* after a resize: rebuild if a pane changed between fit and scroll mode */
static void fit_columns(void)
{
    int i;
    BOOL change = FALSE;
    for (i = 0; i < ZPANES; i++) {
        struct Gadget *g = (struct Gadget *)zpane[i].lb;
        LONG n;
        if (!g || g->Width <= 0)
            continue;
        n = name_width(g->Width);
        if (n - G->lbname[i] > 6 || G->lbname[i] - n > 6) {
            G->lbname[i] = n;
            G->lbgw[i] = g->Width;
            change = TRUE;
        }
    }
    if (change)
        rebuild_panes();
}

/* ------------------------------------------------------------------ */

/* where a window w wide and h high goes: the middle of Zorro's window, or of
 * the screen. (window.class centres a window by its smallest size, not by
 * the one it opens with: too far right and down.) */
LONG gui_mid_x(LONG w)
{
    LONG x = zwin ? zwin->LeftEdge + (zwin->Width - w) / 2 : (zscr->Width - w) / 2;
    if (x > zscr->Width - w)
        x = zscr->Width - w;
    return x < 0 ? 0 : x;
}

LONG gui_mid_y(LONG h)
{
    LONG y = zwin ? zwin->TopEdge + (zwin->Height - h) / 2 : (zscr->Height - h) / 2;
    if (y > zscr->Height - h)
        y = zscr->Height - h;
    return y < zscr->BarHeight + 1 ? zscr->BarHeight + 1 : y;
}

void gui_busy(BOOL on)
{
    G->busy += on ? 1 : -1;
    if (!zwin)
        return;
    if (G->busy > 0)
        SetWindowPointer(zwin, WA_BusyPointer, TRUE, WA_PointerDelay, TRUE, TAG_DONE);
    else {
        G->busy = 0;
        SetWindowPointer(zwin, TAG_DONE);
    }
}

static struct Task *guitask;

/* Our windows do nothing while a question is open. Behind them it would be
 * out of sight, and Zorro would look frozen: when one of them is made the
 * active one, the question comes to the front. */
static ULONG wait_owed;             /* signals of theirs we took */
static ULONG wait_seen;             /* how often they were activated */

static ULONG activations(ULONG *sigs)
{
    ZWinCtx *c = zwins;
    ULONG n = 0;
    BOOL desk = zdesk != NULL;
    *sigs = 0;
    while (c || desk) {
        struct Window *w = c ? c->win : zdesk;
        struct Node *m;
        if (c) c = c->next;
        else desk = FALSE;
        if (!w || !w->UserPort)
            continue;
        *sigs |= 1UL << w->UserPort->mp_SigBit;
        Forbid();
        for (m = w->UserPort->mp_MsgList.lh_Head; m->ln_Succ; m = m->ln_Succ)
            n += ((struct IntuiMessage *)m)->Class == IDCMP_ACTIVEWINDOW;
        Permit();
    }
    return n;
}

void gui_raise(struct Window *front)
{
    ULONG ours, now = activations(&ours);
    if (now > wait_seen && front) {
        WindowToFront(front);
        ActivateWindow(front);
    }
    wait_seen = now;
}

ULONG gui_wait(ULONG sig, struct Window *front)
{
    ULONG ours, got;
    if (FindTask(NULL) != guitask)
        return Wait(sig);
    do {
        activations(&ours);
        got = Wait(sig | ours);
        wait_owed |= got & ours & ~sig;
        if (got & desktop_sigmask())
            desktop_repaint();
        gui_raise(front);
    } while (!(got & sig));
    return got & sig;
}

/* the question is gone: the windows get their signals */
void gui_wait_done(void)
{
    if (FindTask(NULL) != guitask)
        return;
    SetSignal(wait_owed, wait_owed);
    wait_owed = wait_seen = 0;
}

/* EasyRequest, with gui_wait() */
LONG gui_easy(struct Window *ref, struct EasyStruct *es, ULONG *idcmp, ...)
{
    ULONG arg[4];
    struct Window *w;
    LONG r;
    int i;
    va_list ap;
    va_start(ap, idcmp);
    for (i = 0; i < 4; i++)
        arg[i] = va_arg(ap, ULONG);
    va_end(ap);
    w = BuildEasyRequestArgs(ref, es, 0, arg);
    if ((ULONG)w <= 1)
        return (LONG)w;
    while ((r = SysReqHandler(w, NULL, FALSE)) == -2)
        if (FindTask(NULL) == guitask)
            gui_wait(1UL << w->UserPort->mp_SigBit, w);
        else if (Wait(1UL << w->UserPort->mp_SigBit | SIGBREAKF_CTRL_E) & SIGBREAKF_CTRL_E) {
            r = 0;              /* the job is stopped: nobody needs to answer */
            break;
        }
    FreeSysRequest(w);
    gui_wait_done();
    return r;
}

BOOL zrexx_quiet;           /* errors during ARexx commands don't block */
char zlasterr[256];

void gui_message(const char *title, const char *text)
{
    xstrlcpy(zlasterr, text, sizeof(zlasterr));
    if (zrexx_quiet) {
        char *s;
        for (s = zlasterr; *s; s++)
            if (*s == '\n') *s = ' ';
        gui_flash(zlasterr);
        return;
    }
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)title, (STRPTR)"%s", (STRPTR)"OK" };
    char *plain = AllocVec(strlen(text) * 2 + 16, MEMF_ANY);    /* names in it: for the system's font */
    if (plain && !ut_latin(text, plain, strlen(text) * 2 + 16))
        ut_typable(text, plain, strlen(text) * 2 + 16);
    gui_easy(zwin, &es, NULL, (ULONG)(plain ? plain : text));
    FreeVec(plain);
}

/* new labels or current tab in a pane's tab bar */
static void refresh_tabbar(Pane *p)
{
    if (!p->tabbar)
        return;
    tabs_labels(p);
    tabbar_redraw(p);
}

void gui_update_location(void)
{
    Pane *p = &zpane[zactive];
    int i;
    if (!zwin)
        return;
    {
        /* a pane went to another folder: its filter bar closes */
        BOOL rb = FALSE;
        for (i = 0; i < ZPANES; i++)
            if (zpane[i].fclose) {
                zpane[i].fclose = FALSE;
                if (zpane[i].fshow) {
                    zpane[i].fshow = FALSE;
                    rb = TRUE;
                }
            }
        if (rb)
            rebuild_panes();
    }
    {
        /* "Prefs - Zorro", or "WorkBenchP32 - Zorro" at a volume root */
        const char *f = path_file(p->path);
        if (p->virt == VIRT_SEARCH) {
            char t[40];
            tab_label(p->path, t, sizeof(t));
            snprintf(G->wintitle, sizeof(G->wintitle), "%s - Zorro", t);
        } else if (p->virt)
            snprintf(G->wintitle, sizeof(G->wintitle), "%s - Zorro",
                     p->virt == VIRT_DEVICES ? "Devices" : "Desktop");
        else if (f[0])
            snprintf(G->wintitle, sizeof(G->wintitle), "%s - Zorro", f);
        else {
            int l = strlen(p->path);
            snprintf(G->wintitle, sizeof(G->wintitle), "%.*s - Zorro", l > 0 ? l - 1 : 0, p->path);
        }
    }
    /* the system's font writes these two: the title in Latin letters, the path in the keyboard's */
    if (ut_latin(G->wintitle, G->pathshown, sizeof(G->pathshown)))
        strcpy(G->wintitle, G->pathshown);
    else
        strcpy(G->wintitle, "Zorro");
    ut_typable(p->path, G->pathshown, sizeof(G->pathshown));
    SetAttrs(zwinobj, WA_Title, (ULONG)G->wintitle, TAG_DONE);
    SetGadgetAttrs((struct Gadget *)G->pathstr, zwin, NULL, STRINGA_TextVal, (ULONG)G->pathshown, TAG_DONE);
    toolbar_disable(G->tools[0], zwin, GID_BACK, p->hpos <= 0);
    toolbar_disable(G->tools[0], zwin, GID_FWD, p->hpos + 1 >= p->hcount);
    for (i = 0; i < ZPANES; i++) {
        set_header(i);
        refresh_tabbar(&zpane[i]);
    }
}

void gui_flash(const char *msg)
{
    if (!zwin)
        return;
    if (!ut_latin(msg, G->statustxt, sizeof(G->statustxt)))     /* names in it: for the system's font */
        ut_typable(msg, G->statustxt, sizeof(G->statustxt));
    G->flash_until = zticks + 25;
    SetGadgetAttrs((struct Gadget *)G->statusbtn, zwin, NULL, GA_Text, (ULONG)G->statustxt, TAG_DONE);
}

void gui_job_progress(void)
{
    static char last[256];
    if (!zwin || !fileops_progress(G->statustxt, sizeof(G->statustxt)))
        return;
    if (!strcmp(last, G->statustxt))
        return;
    strcpy(last, G->statustxt);
    SetGadgetAttrs((struct Gadget *)G->statusbtn, zwin, NULL, GA_Text, (ULONG)G->statustxt, TAG_DONE);
}

/* from the timer: a flashed message gives way to the status again */
void gui_flash_tick(void)
{
    if (zwin && G->flash_until && zticks >= G->flash_until) {
        G->flash_until = 0;
        gui_update_status();
    }
}

void gui_update_status(void)
{
    if (!zwin || zticks < G->flash_until)
        return;
    if (zjob) {
        gui_job_progress();
        return;
    }
    pane_status(&zpane[zactive], G->statustxt, sizeof(G->statustxt));
    SetGadgetAttrs((struct Gadget *)G->statusbtn, zwin, NULL, GA_Text, (ULONG)G->statustxt, TAG_DONE);
}

void gui_set_active(int i)
{
    if (i == zactive || (zsplit == SPLIT_NONE))
        return;
    zactive = i;
    gui_update_location();
    gui_update_status();
}

/* clicks still waiting in the window's port name their gadget, and
 * window.class looks into it: not when the gadget is gone (the ID says enough) */
static void forget_clicks(void)
{
    struct Node *n;
    if (!zwin->UserPort)
        return;
    Forbid();
    for (n = zwin->UserPort->mp_MsgList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        struct IntuiMessage *im = (struct IntuiMessage *)n;
        struct TagItem *t;
        if (im->Class == IDCMP_IDCMPUPDATE && im->IAddress
            && (t = FindTagItem(LAYOUT_RelAddress, (struct TagItem *)im->IAddress)))
            t->ti_Data = 0;
    }
    Permit();
}

/*
 * No clicks for the gadgets while they are laid out anew. layout.gadget 47
 * draws first (the window's layer) and takes its own semaphore then; a click
 * goes the other way round in input.device, and on a slow Amiga the two met:
 * each waited for the other, and nothing moved any more. An empty requester
 * keeps the clicks away.
 */
static BOOL hold_clicks(struct Window *w, struct Requester *rq)
{
    InitRequester(rq);
    return Request(rq, w);
}

static void rebuild_panes2(void);
static void rebuild_panes(void)
{
    struct Requester rq;
    struct Window *w = zwin;
    BOOL held;
    if (!zwinobj || !w)
        return;
    held = hold_clicks(w, &rq);
    rebuild_panes2();
    if (held)
        EndRequest(&rq, w);
}

static void rebuild_panes2(void)
{
    Object *np, *old;
    int i;
    for (i = 0; i < ZPANES; i++) {
        STRPTR t = NULL;
        pane_detach(&zpane[i]);
        if (zpane[i].ftext) {
            GetAttr(STRINGA_TextVal, zpane[i].ftext, (ULONG *)&t);
            xstrlcpy(zpane[i].inside, zpane[i].fshow && t ? (char *)t : "", sizeof(zpane[i].inside));
        }
    }
    /* SetAttrs, not SetGadgetAttrs: nothing may render before WM_RETHINK
     * has laid the new gadgets out */
    old = G->panesgrp;
    if (!(np = make_panes())) {
        G->panesgrp = old;
        return;
    }
    SetAttrs(G->rightgrp, LAYOUT_ModifyChild, (ULONG)old, CHILD_ReplaceObject, (ULONG)np, TAG_DONE);
    forget_clicks();
    /* the new listbrowsers were created with their lists attached */
    DoMethod(zwinobj, WM_RETHINK);
    blank_off();
    for (i = 0; i < ZPANES; i++)
        if (zpane[i].grid)
            grid_show(&zpane[i], zpane[i].cursor);
    /* the estimate may be off: correct once with the real widths */
    for (i = 0; i < ZPANES; i++) {
        struct Gadget *g = (struct Gadget *)zpane[i].lb;
        if (g && g->Width > 0) {
            LONG n = name_width(g->Width);
            if (n - G->lbname[i] > 6 || G->lbname[i] - n > 6) {
                G->lbname[i] = n;
                G->lbgw[i] = g->Width;
                rebuild_panes2();
                return;
            }
        }
    }
}

void gui_set_split(int mode)
{
    int i;

    if (mode == zsplit || !zwin)
        return;
    for (i = 0; i < ZPANES; i++)
        pane_detach(&zpane[i]);
    zsplit = mode;

    /* the second pane starts where the first one is */
    if (mode != SPLIT_NONE) {
        int other = zactive ^ 1;
        if (!zpane[other].path[0])
            pane_go(&zpane[other], zpane[zactive].path, TRUE);
    }

    estimate_columns(zwin->Width - zwin->BorderLeft - zwin->BorderRight);
    rebuild_panes();
    menu_check(CMD_UNSPLIT, mode == SPLIT_NONE);
    menu_check(CMD_SPLITV, mode == SPLIT_VERT);
    menu_check(CMD_SPLITH, mode == SPLIT_HORIZ);
    gui_update_location();
    gui_update_status();
}

/* tabs.c: a pane's tabs changed; relayout when the view changed or the
 * tab bar comes or goes */
void gui_tabs_changed(Pane *p, BOOL relayout)
{
    ZWinCtx *old = zcur;
    zcur = p->ctx;
    if (zwin) {
        if (relayout || (p->tabbar != NULL) != (p->ntabs > 1))
            rebuild_panes();
        else
            refresh_tabbar(p);
        if (p->lb)
            SetGadgetAttrs((struct Gadget *)p->lb, zwin, NULL, LISTBROWSER_SortColumn, p->sortby + 1, TAG_DONE);
        gui_update_location();
        gui_update_status();
    }
    zcur = old;
}

/* ------------------------------------------------------------------ */

static void toggle_preview(void);

/* the screen and what all windows share */
BOOL gui_open(BOOL show)
{
    guitask = FindTask(NULL);
    if (!(zscr = LockPubScreen(NULL)))
        return FALSE;
    zdri = GetScreenDrawInfo(zscr);
    DBG("screen locked");
    icons_init(zscr);
    DBG("icons ok");
    measure_columns();
    fix_mutex();
    fix_themes();
    if (!(vi = visual_info(zscr)))
        return FALSE;
    {
        int i;
        for (i = 0; i < ZPANES; i++) {
            pane_init(&nowin.pane[i], i);
            nowin.pane[i].ctx = &nowin;
        }
    }
    return show ? gui_new_window(NULL, FALSE) : TRUE;
}

/* a window did not open: say so (it used to look as if nothing happened) */
static BOOL no_window(void)
{
    gui_message("Zorro", "There is not enough free memory to open a window.\n"
                         "Close other windows or programs and try again.");
    return FALSE;
}

static int nwindows(void)
{
    ZWinCtx *c;
    int n = 0;
    FOR_WINDOWS(c)
        n++;
    return n;
}

/* a new file manager window, which becomes the current one. path NULL:
 * where the user left off */
BOOL gui_exact_box;
BOOL gui_new_window(const char *path, BOOL split)
{
    ZWinCtx *c, **tail;
    ULONG w, h;
    WORD x, y, off;
    static WORD extra = -1;             /* see below */
    int i;

    if (nwindows() >= 8) {
        gui_message("Zorro", "Close a window first: Zorro opens up to 8.");
        return FALSE;
    }
    if (!(c = AllocVec(sizeof(ZWinCtx), MEMF_ANY | MEMF_CLEAR)))
        return no_window();
    if (!(c->gui = AllocVec(sizeof(struct GuiWin), MEMF_ANY | MEMF_CLEAR))) {
        FreeVec(c);
        return no_window();
    }
    off = gui_exact_box ? 0 : nwindows() * 24;  /* cascade */
    for (i = 0; i < ZPANES; i++) {
        Pane *p = &c->pane[i];
        pane_init(p, i);
        p->ctx = c;
        p->sortby = zprefs.sort[i] >= SORT_NAME && zprefs.sort[i] <= SORT_DATE ? zprefs.sort[i] : SORT_NAME;
        p->sortrev = zprefs.rev[i];
        p->showinfo = zprefs.showinfo;
        /* as it was left, from the start: a change later is a new layout */
        p->view = zprefs.view[i] == VIEW_ICONS ? VIEW_ICONS : VIEW_LIST;
    }
    c->split = zprefs.split == SPLIT_VERT || zprefs.split == SPLIT_HORIZ ? zprefs.split :
               split ? SPLIT_VERT : SPLIT_NONE;
    for (tail = &zwins; *tail; tail = &(*tail)->next)
        ;
    *tail = c;
    zcur = c;

    fix_themes();                       /* the theme checked now */
    openwith_changed();                 /* the menu is made from the rules as they are */
    if ((G->menus = make_menus()))
        menus_init(G->menus);
    menu_check(CMD_TOGGLEINFO, zpane[0].showinfo);
    menu_check(CMD_SESSION, zprefs.session);
    menu_check(CMD_THUMBS, !zprefs.nothumbs);
    menu_check(CMD_UNSPLIT, zsplit == SPLIT_NONE);
    menu_check(CMD_SPLITV, zsplit == SPLIT_VERT);
    menu_check(CMD_SPLITH, zsplit == SPLIT_HORIZ);
    if (extra < 0)                      /* what 3.2 does; put right below if not */
        extra = IntuitionBase->LibNode.lib_Version >= 47 ? 9 : 0;

    w = zscr->Width * 3 / 4;
    h = zscr->Height * 3 / 4;
    if (w < 560) w = zscr->Width;
    if (h < 300) h = zscr->Height - zscr->BarHeight - 1;
    if (!zprefs.w) {
        /* the first start: in the middle. Not WPOS_CENTERSCREEN, which reckons
         * with the smallest size and leaves the window in the corner */
        zprefs.w = w;
        zprefs.h = h;
        zprefs.x = (zscr->Width - w) / 2;
        zprefs.y = zscr->BarHeight + 1 + (zscr->Height - zscr->BarHeight - 1 - h) / 2;
    }
    if (zprefs.w) {
        /* the saved box, kept on this screen */
        if (zprefs.w > zscr->Width) zprefs.w = zscr->Width;
        if (zprefs.h > zscr->Height - zscr->BarHeight - 1) zprefs.h = zscr->Height - zscr->BarHeight - 1;
        if (zprefs.w < 400) zprefs.w = 400;
        if (zprefs.h < 250) zprefs.h = 250;
        if (zprefs.x < 0 || zprefs.x + zprefs.w > zscr->Width) zprefs.x = zscr->Width - zprefs.w;
        if (zprefs.y < zscr->BarHeight + 1 || zprefs.y + zprefs.h > zscr->Height)
            zprefs.y = zscr->Height - zprefs.h;
        w = zprefs.w - 20;
    }
    x = zprefs.x;
    y = zprefs.y;
    if (off) {
        x = x + off + zprefs.w <= zscr->Width ? x + off : x - off > 0 ? x - off : 0;
        y = y + off + zprefs.h <= zscr->Height ? y + off : y - off > zscr->BarHeight ? y - off : zscr->BarHeight + 1;
    }
    estimate_columns(w);

    /* the zoom gadget maximizes: its other box is the screen below the
     * title bar (or, if the window already fills it, 3/4 of it) */
    {
        WORD top = zscr->BarHeight + 1, fw = zscr->Width, fh = zscr->Height - top;
        WORD nw = zprefs.w ? zprefs.w : w, nh = zprefs.w ? zprefs.h : h;
        if (nw >= fw - 8 && nh >= fh - 8) {
            G->zoombox[2] = fw * 3 / 4;
            G->zoombox[3] = fh * 3 / 4;
            G->zoombox[0] = (fw - G->zoombox[2]) / 2;
            G->zoombox[1] = top + (fh - G->zoombox[3]) / 2;
        } else {
            G->zoombox[0] = 0;
            G->zoombox[1] = top;
            G->zoombox[2] = fw;
            G->zoombox[3] = fh;
        }
    }
    {
        /* where the user left off, unless told; a folder that is gone is
         * no reason for a requester */
        BOOL q = zrexx_quiet;
        zrexx_quiet = TRUE;
        if (zsplit != SPLIT_NONE && !(path && path[0]) && zprefs.path[1][0] && zprefs.split)
            pane_preload(&zpane[1], zprefs.path[1]);
        pane_preload(&zpane[0], path && path[0] ? path : zprefs.path[0][0] ? zprefs.path[0] : "SYS:");
        zrexx_quiet = q;
    }
    G->appport = CreateMsgPort();
    if (!(G->appicon = GetDiskObject((STRPTR)"PROGDIR:Zorro")))
        G->appicon = GetDefDiskObject(WBDRAWER);
    zwinobj = WindowObject,
        WA_Title, (ULONG)"Zorro",
        WA_ScreenTitle, (ULONG)"Zorro " ZORRO_VERSION " - File Manager",
        WA_PubScreen, (ULONG)zscr,
        zprefs.w ? WA_Left : TAG_IGNORE, x,
        zprefs.w ? WA_Top : TAG_IGNORE, y,
        zprefs.w ? WA_Width : WA_InnerWidth, zprefs.w ? zprefs.w : w,
        zprefs.w ? WA_Height : WA_InnerHeight, zprefs.w ? zprefs.h - extra : h,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_Activate, TRUE,
        WA_NewLookMenus, TRUE,
        WA_ReportMouse, TRUE,           /* the right button: see rmb_track() */
        WA_SizeBBottom, TRUE,
        WA_Zoom, (ULONG)G->zoombox,
        WA_IDCMP, IDCMP_RAWKEY | IDCMP_MENUPICK | IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_NEWSIZE |
                  IDCMP_ACTIVEWINDOW | IDCMP_GADGETDOWN | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE,
        zprefs.w ? TAG_IGNORE : WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_IconifyGadget, TRUE,
        WINDOW_IconTitle, (ULONG)"Zorro",
        /* without a port window.class cannot iconify (the gadget did nothing) */
        G->appport ? WINDOW_AppPort : TAG_IGNORE, (ULONG)G->appport,
        G->appicon ? WINDOW_Icon : TAG_IGNORE, (ULONG)G->appicon,
        WINDOW_IconNoDispose, TRUE,
        WINDOW_MenuStrip, (ULONG)G->menus,
        WINDOW_GadgetHelp, TRUE,
        WINDOW_HintInfo, (ULONG)hints,
        WINDOW_ParentGroup, G->root = VLayoutObject,
            GA_ID, GID_ROOT,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,

            /* toolbar */
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_SpaceInner, FALSE,
                LAYOUT_AddChild, G->tools[0] = toolbar_create(tools_left, GID_TOOLL), CHILD_WeightedWidth, 0,
                LAYOUT_AddChild, G->pathstr = StringObject,
                    GA_ID, GID_PATH,
                    GA_RelVerify, TRUE,
                    STRINGA_MaxChars, ZPATH_MAX - 1,
                    STRINGA_TextVal, (ULONG)"",
                End,
                CHILD_WeightedWidth, 100,
                CHILD_MinWidth, 120,
                LAYOUT_AddChild, G->tools[1] = toolbar_create(tools_right, GID_TOOLR), CHILD_WeightedWidth, 0,
            End,
            CHILD_WeightedHeight, 0,

            /* places | panes */
            LAYOUT_AddChild, G->mainrow = HLayoutObject,
                GA_ID, GID_MAIN,
                LAYOUT_SpaceOuter, FALSE,
                LAYOUT_AddChild, places_create(),
                CHILD_WeightedWidth, 20,
                CHILD_WeightBar, TRUE,
                LAYOUT_AddChild, G->rightgrp = HLayoutObject,
                    LAYOUT_SpaceOuter, FALSE,
                    LAYOUT_AddChild, make_panes(),
                End,
                CHILD_WeightedWidth, 80,
            End,

            /* status bar */
            LAYOUT_AddChild, G->statusbtn = ButtonObject,
                GA_ID, GID_STATUS,
                GA_ReadOnly, TRUE,
                GA_Text, (ULONG)"",
                BUTTON_Justification, BCJ_LEFT,
                BUTTON_BevelStyle, BVS_NONE,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;

    DBG("winobj %x", zwinobj);
    if (!zwinobj || !(zwin = RA_OpenWindow(zwinobj))) {
        gui_close_window(c);
        return no_window();
    }
    blank_off();
    /* window.class opens it some lines higher than asked (9 on 3.2), so it
     * would grow each time it is opened where it was: put it right, and ask
     * for that much less from now on */
    if (zprefs.w && zwin->Height != zprefs.h) {
        WORD d = zwin->Height - zprefs.h;
        if (extra + d >= 0 && extra + d < 40)
            extra += d;
        ChangeWindowBox(zwin, x, y, zprefs.w, zprefs.h);
    }
    fit_columns();

    if (path && path[0]) {
        if (!zpane[0].path[0] && !pane_go(&zpane[0], path, TRUE))
            pane_go(&zpane[0], "SYS:", TRUE);
    } else {
        /* reopen where the user left off (local folders only); a folder
         * that is gone is no reason for a requester */
        BOOL q = zrexx_quiet;
        zrexx_quiet = TRUE;
        if (!zpane[1].path[0] && zprefs.path[1][0] && zprefs.split && !pane_go(&zpane[1], zprefs.path[1], TRUE))
            pane_go(&zpane[1], "SYS:", TRUE);
        if (!zpane[0].path[0] && !pane_go(&zpane[0], zprefs.path[0][0] ? zprefs.path[0] : "SYS:", TRUE))
            pane_go(&zpane[0], "SYS:", TRUE);
        zrexx_quiet = q;
    }
    if (zsplit != SPLIT_NONE && !zpane[1].path[0])
        pane_go(&zpane[1], zpane[0].path, TRUE);        /* starts where the first one is */
    if (zprefs.preview && !zpreview_on)
        toggle_preview();
    gui_update_location();
    gui_update_status();
    return TRUE;
}

/* a window that is open, for commands from outside: the current one, or
 * another; FALSE: all are iconified, or there is only the desktop */
BOOL gui_have_window(void)
{
    ZWinCtx *c;
    if (zwin)
        return TRUE;
    FOR_WINDOWS(c)
        if (c->win && !c->closing) {
            zcur = c;
            return TRUE;
        }
    return FALSE;
}

/* close a window and free what it had; another one becomes current */
void gui_close_window(ZWinCtx *c)
{
    ZWinCtx **pp;
    int i;
    zcur = c;
    if (zwin)
        gui_save_state();
    for (i = 0; i < ZPANES; i++)
        pane_detach(&zpane[i]);
    if (zwinobj)
        DisposeObject(zwinobj);
    zwinobj = NULL;
    forget_gadgets();
    if (G->appport) {
        struct Message *m;
        while ((m = GetMsg(G->appport)))
            ReplyMsg(m);
        DeleteMsgPort(G->appport);
        G->appport = NULL;
    }
    if (G->appicon)
        FreeDiskObject(G->appicon);
    G->appicon = NULL;
    zwin = NULL;
    zplaces = NULL;
    zpreview = NULL;
    for (i = 0; i < ZPANES; i++)
        pane_free(&zpane[i]);
    places_free();
    preview_free();
    for (i = 0; i < ZPANES; i++)
        if (G->hdrimg[i])
            DisposeObject(G->hdrimg[i]);
    if (G->menus)
        FreeMenus(G->menus);
    for (pp = &zwins; *pp; pp = &(*pp)->next)
        if (*pp == c) {
            *pp = c->next;
            break;
        }
    FreeVec(c->gui);
    FreeVec(c);
    zcur = zwins ? zwins : &nowin;
}

/* the window whose pane shows path, or NULL */
static ZWinCtx *window_at(const char *path)
{
    ZWinCtx *c;
    FOR_WINDOWS(c)
        if (c->win && !Stricmp((STRPTR)c->pane[c->active].path, (STRPTR)path))
            return c;
    return NULL;
}

/* from the desktop or another Zorro: show path (a folder) in a window,
 * as Workbench does: the one already showing it, or a new one */
void gui_show(const char *path)
{
    ZWinCtx *c = NULL;
    if (path && path[0])
        c = window_at(path);
    else
        FOR_WINDOWS(c)
            if (c->win)
                break;
    if (!c) {
        gui_new_window(path, FALSE);
        return;
    }
    zcur = c;
    WindowToFront(zwin);
    ActivateWindow(zwin);
}

/* the window's close gadget, Close and Quit: in desktop mode, or with
 * other windows open, only this window closes */
static BOOL gui_hide(void)
{
    zcur->closing = TRUE;
    return zdesk != NULL || nwindows() > 1;
}

static struct IOStdReq ioreq;    /* input.device, see held_qualifiers */

/* everything, at the end */
void gui_close(void)
{
    while (zwins)
        gui_close_window(zwins);
    zcur = &nowin;
    {
        int i;
        for (i = 0; i < ZPANES; i++)
            pane_free(&nowin.pane[i]);
    }
    tabbar_cleanup();
    toolbar_cleanup();
    openwith_free();
    if (ioreq.io_Device)
        CloseDevice((struct IORequest *)&ioreq);
    ioreq.io_Device = NULL;
    if (vi) FreeVisualInfo(vi);
    vi = NULL;
    icons_free();
    ut_free();
    if (blanks.lh_Head)
        FreeListBrowserList(&blanks);
    if (zdri) FreeScreenDrawInfo(zscr, zdri);
    if (zscr) UnlockPubScreen(NULL, zscr);
    zscr = NULL;
    zdri = NULL;
}

/* all windows */
ULONG gui_sigmask(void)
{
    ULONG all = 0;
    ZWinCtx *c;
    FOR_WINDOWS(c) {
        ULONG sig = 0;
        struct GuiWin *gw = c->gui;
        if (c->winobj)
            GetAttr(WINDOW_SigMask, c->winobj, &sig);
        if (gw && gw->appport)
            sig |= 1UL << gw->appport->mp_SigBit;
        all |= sig;
    }
    return all;
}

/* input for any window; FALSE: quit Zorro */
BOOL gui_input(ULONG sig)
{
    ZWinCtx *c, *next;
    for (c = zwins; c; c = next) {
        ULONG wsig = 0, result;
        UWORD code;
        next = c->next;
        if (c->winobj)
            GetAttr(WINDOW_SigMask, c->winobj, &wsig);
        if (c->gui && ((struct GuiWin *)c->gui)->appport)
            wsig |= 1UL << ((struct GuiWin *)c->gui)->appport->mp_SigBit;
        if (!(sig & wsig))
            continue;
        zcur = c;
        while ((result = RA_HandleInput(zwinobj, &code)) != WMHI_LASTMSG) {
            if (!gui_handle(result, code)) {
                if (!c->closing)
                    return FALSE;
                break;
            }
            if (c->closing)
                break;
        }
    }
    return gui_reap();
}

/* close the windows marked for it (Quit on the desktop closes them all);
 * FALSE: nothing is left open */
BOOL gui_reap(void)
{
    ZWinCtx *c, *next;
    for (c = zwins; c; c = next) {
        next = c->next;
        if (c->closing)
            gui_close_window(c);
    }
    return zwins || zdesk;
}

/* ------------------------------------------------------------------ */
/* commands                                                            */

/* Ctrl+L: the location field with the whole path marked, so what is
 * typed replaces it (as in browsers and other file managers) */
static void activate_path(void)
{
    STRPTR s = NULL;
    LONG len;
    if (!zwin)
        return;
    GetAttr(STRINGA_TextVal, G->pathstr, (ULONG *)&s);
    len = s ? strlen((char *)s) : 0;
    ActivateLayoutGadget((struct Gadget *)G->root, zwin, NULL, (ULONG)G->pathstr);
    if (len > 0)
        SetGadgetAttrs((struct Gadget *)G->pathstr, zwin, NULL,
                       STRINGA_BufferPos, len,
                       STRINGA_Mark, (ULONG)(len - 1),        /* 0..len-1 */
                       TAG_DONE);
}

static void toggle_info(void)
{
    int i;
    for (i = 0; i < ZPANES; i++) {
        zpane[i].showinfo = !zpane[i].showinfo;
        if (zpane[i].path[0])
            pane_refresh(&zpane[i], TRUE);
    }
    menu_check(CMD_TOGGLEINFO, zpane[0].showinfo);
}

static void toggle_preview(void)
{
    struct Requester rq;
    struct Window *w = zwin;
    Object *o = NULL;
    BOOL held;
    if (!w || (!zpreview_on && !(o = preview_create())))
        return;
    held = hold_clicks(w, &rq);
    if (!zpreview_on) {
        SetAttrs(G->rightgrp, LAYOUT_ModifyChild, (ULONG)G->panesgrp, CHILD_WeightBar, TRUE, TAG_DONE);
        SetAttrs(G->rightgrp, LAYOUT_AddChild, (ULONG)o, CHILD_WeightedWidth, 40, TAG_DONE);
        zpreview_on = TRUE;
        preview_invalidate();
    } else {
        zpreview_on = FALSE;
        SetAttrs(G->rightgrp, LAYOUT_RemoveChild, (ULONG)zpreview, TAG_DONE);
        SetAttrs(G->rightgrp, LAYOUT_ModifyChild, (ULONG)G->panesgrp, CHILD_WeightBar, FALSE, TAG_DONE);
        zpreview = NULL;
        preview_free();
    }
    DoMethod(zwinobj, WM_RETHINK);
    fit_columns();
    if (held)
        EndRequest(&rq, w);
    menu_check(CMD_PREVIEW, zpreview_on);
}

/* archives open in a pane are read-only */
/* the qualifier keys held down now (input.device), for gadget messages
 * that do not carry them */
static UWORD held_qualifiers(void)
{
    static BOOL tried;
    if (!tried) {
        tried = TRUE;
        if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)&ioreq, 0))
            ioreq.io_Device = NULL;
    }
    if (!ioreq.io_Device)
        return 0;
    {
        struct Library *InputBase = (struct Library *)ioreq.io_Device;
        return PeekQualifier();
    }
}

/* Ctrl+F: the filter bar of the active pane, with the cursor in it */
static void filter_open(Pane *p)
{
    if (!p->fshow) {
        p->fshow = TRUE;
        p->fclose = FALSE;
        rebuild_panes();
    }
    if (p->fstr && zwin)
        ActivateLayoutGadget((struct Gadget *)G->root, zwin, NULL, (ULONG)p->fstr);
}

static void filter_close(Pane *p)
{
    pane_set_filter(p, "");
    if (p->fshow) {
        p->fshow = FALSE;
        rebuild_panes();
    }
    gui_update_status();
}

/* the texts of the filter bar search the folder and its subfolders */
static void filter_search(Pane *p)
{
    STRPTR t = NULL, w = NULL;
    char url[ZPATH_MAX], root[ZPATH_MAX], pat[64], text[64];
    if (p->fstr)
        GetAttr(STRINGA_TextVal, p->fstr, (ULONG *)&t);
    if (p->ftext)
        GetAttr(STRINGA_TextVal, p->ftext, (ULONG *)&w);
    if ((!t || !t[0]) && (!w || !w[0])) {
        gui_flash("Type a name, or words to find inside the files");
        return;
    }
    if (p->virt == VIRT_SEARCH && search_parse(p->path, root, sizeof(root), pat, sizeof(pat)))
        ;                               /* a new search in the same folder */
    else if (p->virt) {
        gui_flash("Open a drive or folder to search it");
        return;
    } else
        xstrlcpy(root, p->path, sizeof(root));
    xstrlcpy(pat, t ? (char *)t : "", sizeof(pat));
    xstrlcpy(text, w ? (char *)w : "", sizeof(text));
    search_url(url, sizeof(url), root, pat, text);
    if (p->view != VIEW_LIST) {         /* results are paths: a list shows them */
        p->view = VIEW_LIST;
        rebuild_panes();
    }
    pane_go(p, url, TRUE);
}

/* from the timer: the filter follows what is typed in the bar */
void gui_filter_tick(void)
{
    int i;
    if ((i = grid_zoom_wanted()))
        icon_zoom(i);
    if (!zwin)
        return;
    for (i = 0; i < ZPANES; i++) {
        Pane *p = &zpane[i];
        STRPTR t = NULL;
        if (!p->fstr || p->fclose)
            continue;
        GetAttr(STRINGA_TextVal, p->fstr, (ULONG *)&t);
        if (t && strcmp(t, p->filter))
            pane_set_filter(p, t);
    }
}

static BOOL writable(Pane *p)
{
    if (p->virt) {
        gui_flash("Open a drive or folder to change files");
        return FALSE;
    }
    if (p->arc) {
        gui_flash("This archive is read-only: copy files out of it instead");
        return FALSE;
    }
    return TRUE;
}

/* another icon theme ("" = Amiga icons), everywhere */
void gui_use_theme(const char *name)
{
    int i, k = name && name[0] ? -1 : 0;
    for (i = 0; k < 0 && i < nthemes; i++)
        if (!Stricmp((STRPTR)themenames[i], (STRPTR)name))
            k = i + 1;
    theme_set(name);
    {
        ZWinCtx *cur = zcur, *c;
        FOR_WINDOWS(c) {
            zcur = c;
            for (i = 0; i < ZPANES; i++)
                if (zpane[i].grid)
                    grid_redraw(&zpane[i]);
                else if (zpane[i].lb && zwin)
                    RefreshGList((struct Gadget *)zpane[i].lb, zwin, NULL, 1);
            if (zplaces && zwin)
                RefreshGList((struct Gadget *)zplaces, zwin, NULL, 1);
            /* the check mark in every window's menu */
            if (zwin)
                ClearMenuStrip(zwin);
            {
                struct MenuItem *it;
                int t;
                for (t = 0; t <= ZTHEMES; t++)
                    if ((it = find_item(CMD_THEME0 + t))) {
                        if (t == k) it->Flags |= CHECKED; else it->Flags &= ~CHECKED;
                    }
            }
            if (zwin)
                ResetMenuStrip(zwin, G->menus);
        }
        zcur = cur;
    }
    desktop_retheme();
    prefs_save();
}

/* a new theme: the menus of all windows are made again. Not at once: the
 * menu that called may still be looked at (see gui_menus_tick) */
static BOOL menus_stale;

void gui_menus_tick(void)
{
    ZWinCtx *cur = zcur, *c;
    if (!menus_stale)
        return;
    menus_stale = FALSE;
    fix_themes();
    FOR_WINDOWS(c) {
        struct Menu *old, *m;
        zcur = c;
        if (!zwin || !(m = make_menus()))
            continue;
        old = G->menus;
        ClearMenuStrip(zwin);
        if (menus_picked(zwin)) {
            /* what was just picked is in the old strip: next tick */
            ResetMenuStrip(zwin, old);
            FreeMenus(m);
            menus_stale = TRUE;
            continue;
        }
        menus_init(m);
        G->menus = m;
        SetMenuStrip(zwin, m);
        if (old)
            FreeMenus(old);
    }
    zcur = cur;
}

/* a Linux icon theme (.tar.gz, .tar.xz, .zip...): ZorroTheme converts
 * it, in its own window with a progress bar, and gives it back to us
 * with INSTALLTHEME */
static BOOL convert_theme(const char *file)
{
    static char cmd[ZPATH_MAX + 340];
    BPTR nil, l = Lock((STRPTR)"PROGDIR:ZorroTheme", SHARED_LOCK);
    ULONG n;
    if (!l) {
        gui_message("Zorro - Install Icon Theme",
                    "This is not a .ztheme file, and ZorroTheme,\n"
                    "which converts Linux icon themes, was not\n"
                    "found next to Zorro. Install-Zorro puts it there.");
        return FALSE;
    }
    /* the full path: PROGDIR: is ours, not the new process's */
    cmd[0] = '"';
    if (!NameFromLock(l, (STRPTR)cmd + 1, 300)) {
        UnLock(l);
        return FALSE;
    }
    UnLock(l);
    n = strlen(cmd);
    snprintf(cmd + n, sizeof(cmd) - n, "\" FROM=\"%s\" INSTALL", file);
    nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
    if (SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, 0, SYS_Asynch, TRUE,
                   NP_StackSize, 65536, TAG_DONE) == -1) {
        if (nil)
            Close(nil);
        gui_message("Zorro - Install Icon Theme", "ZorroTheme could not be started.");
        return FALSE;
    }
    return TRUE;
}

/* put the theme in a .ztheme file into PROGDIR:Themes and use it */
BOOL gui_install_theme(const char *file)
{
    char name[32];
    static char err[160];
    int n;
    {
        /* not a .ztheme: a Linux theme to convert first */
        BPTR f = Open((STRPTR)file, MODE_OLDFILE);
        char magic[4] = { 0 };
        if (f) {
            Read(f, magic, 4);
            Close(f);
            if (memcmp(magic, "ZTP1", 4))
                return convert_theme(file);
        }
    }
    n = theme_peek(file, name, err, sizeof(err));
    if (n > 0 && !zrexx_quiet) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"Zorro - Install Icon Theme",
                                 n == 2 ? (STRPTR)"The icon theme \"%s\" is installed already.\nReplace it?"
                                        : (STRPTR)"Install the icon theme \"%s\"?",
                                 n == 2 ? (STRPTR)"Replace|Cancel" : (STRPTR)"Install|Cancel" };
        if (gui_easy(zwin, &es, NULL, (ULONG)name) != 1)
            return FALSE;
    }
    if (n > 0) {
        gui_busy(TRUE);
        if (n == 2 && !Stricmp((STRPTR)ztheme, (STRPTR)name))
            theme_free();               /* its icons are read again */
        n = theme_install(file, err, sizeof(err));
        gui_busy(FALSE);
    }
    if (n <= 0) {
        gui_message("Zorro - Install Icon Theme", err);
        return FALSE;
    }
    fix_themes();
    menus_stale = TRUE;
    gui_use_theme(name);              /* past the 16 in the menu: Manage... has it */
    return TRUE;
}

void gui_themes_changed(void)
{
    fix_themes();
    menus_stale = TRUE;
}

/* take an installed theme out; the one in use gives way to the Amiga icons */
BOOL gui_remove_theme(const char *name, BOOL ask)
{
    BOOL ok;
    if (!theme_exists(name))
        return FALSE;
    if (ask) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"Zorro - Icon Themes",
                                 (STRPTR)"Remove the icon theme \"%s\"?\nIts drawer in Zorro's Themes drawer is deleted.",
                                 (STRPTR)"Remove|Cancel" };
        if (gui_easy(zwin, &es, NULL, (ULONG)name) != 1)
            return FALSE;
    }
    if (!Stricmp((STRPTR)ztheme, (STRPTR)name))
        gui_use_theme("");
    gui_busy(TRUE);
    ok = theme_remove(name);
    gui_busy(FALSE);
    gui_themes_changed();
    if (!ok && ask)
        gui_message("Zorro - Icon Themes", "The theme could not be removed completely.\n"
                    "Is the disk write protected, or a file in use?");
    return ok;
}

void gui_pick_theme(void)
{
    struct Library *AslBase;
    struct FileRequester *fr;
    static char path[ZPATH_MAX];
    BOOL picked = FALSE;
    if (!(AslBase = OpenLibrary((STRPTR)"asl.library", 39)))
        return;
    xstrlcpy(path, zwin && !zpane[zactive].rem && !zpane[zactive].arc && !zpane[zactive].virt ?
             (char *)zpane[zactive].path : "SYS:", sizeof(path));
    if ((fr = AllocAslRequestTags(ASL_FileRequest,
                                  ASLFR_Screen, (ULONG)zscr,
                                  ASLFR_TitleText, (ULONG)"Install Icon Theme: a .ztheme or a Linux icon theme",
                                  ASLFR_InitialDrawer, (ULONG)path,
                                  ASLFR_InitialPattern, (ULONG)"#?.(ztheme|tar|gz|tgz|xz|txz|bz2|tbz|tbz2|zip)",
                                  ASLFR_DoPatterns, TRUE,
                                  ASLFR_PositiveText, (ULONG)"Install",
                                  ASLFR_RejectIcons, TRUE,
                                  TAG_DONE))) {
        if (AslRequestTags(fr, ASLFR_Window, (ULONG)zwin, TAG_DONE) && fr->fr_File[0]) {
            xstrlcpy(path, (char *)fr->fr_Drawer, sizeof(path));
            picked = AddPart((STRPTR)path, fr->fr_File, sizeof(path));
        }
        FreeAslRequest(fr);
    }
    CloseLibrary(AslBase);
    if (picked)
        gui_install_theme(path);
}

BOOL gui_command(ULONG cmd)
{
    Pane *p = &zpane[zactive];
    Pane *o = &zpane[zactive ^ 1];

    if (cmd >= CMD_USER0) {
        openwith_menu_run(p, cmd - CMD_USER0);
        return TRUE;
    }
    switch (cmd) {
    case CMD_CUT: case CMD_PASTE: case CMD_DELETE: case CMD_TRASH: case CMD_RENAME: case CMD_MKDIR:
    case CMD_MOVE_OTHER:
        if (!writable(p)) return TRUE;
        break;
    case CMD_COPY: case CMD_COPY_OTHER: case CMD_EXTRACT: case CMD_COMPRESS:
        if (p->virt == VIRT_DEVICES || (p->virt && cmd != CMD_COPY && cmd != CMD_COPY_OTHER)) {
            gui_flash("Open a drive to copy its files");
            return TRUE;
        }
        break;
    }
    if ((cmd == CMD_COPY_OTHER || cmd == CMD_MOVE_OTHER) && zsplit != SPLIT_NONE && !writable(o))
        return TRUE;
    if (cmd >= CMD_THEME0 && cmd <= CMD_THEME0 + ZTHEMES) {
        int k = cmd - CMD_THEME0;
        if (k <= nthemes)
            gui_use_theme(k ? themenames[k - 1] : "");
        return TRUE;
    }

    switch (cmd) {
    case CMD_OPEN:       pane_open_selected(p); break;
    case CMD_LOCATION:   activate_path(); break;
    case CMD_QUIT:
        if (!zdesk)
            return FALSE;
        {
            ZWinCtx *c;
            FOR_WINDOWS(c)
                c->closing = TRUE;      /* the desktop stays */
        }
        return TRUE;
    case CMD_NEWWINDOW: {
        char here[ZPATH_MAX];
        xstrlcpy(here, p->path, sizeof(here));
        gui_new_window(here[0] && !p->rem ? here : NULL, FALSE);
        break;
    }
    case CMD_CLOSE:      return gui_hide();
    case CMD_NEWTAB: {
        char here[ZPATH_MAX];
        xstrlcpy(here, p->path[0] ? p->path : "SYS:", sizeof(here));
        tab_new(p, here, TRUE);
        break;
    }
    case CMD_CLOSETAB:
        if (p->ntabs > 1)
            tab_close(p, p->curtab);
        else
            return gui_hide();
        break;
    case CMD_FIND:       filter_open(p); break;
    case CMD_OPENWITH:   openwith_pick(p); break;
    case CMD_EDITOPENWITH: openwith_edit(); break;
    case CMD_THUMBS: {
        ZWinCtx *cur = zcur, *c;
        int i;
        zprefs.nothumbs = !zprefs.nothumbs;
        prefs_save();
        FOR_WINDOWS(c) {
            zcur = c;
            menu_check(CMD_THUMBS, !zprefs.nothumbs);
            for (i = 0; i < ZPANES; i++) {
                grid_thumbs_drop(&zpane[i]);
                if (zpane[i].grid)
                    grid_redraw(&zpane[i]);
            }
        }
        zcur = cur;
        break;
    }
    case CMD_SESSION: {
        ZWinCtx *cur = zcur, *c;
        session_enable(!zprefs.session);
        prefs_save();
        FOR_WINDOWS(c) {
            zcur = c;
            menu_check(CMD_SESSION, zprefs.session);
        }
        zcur = cur;
        break;
    }
    case CMD_WALLPAPER: {
        ZEntry *v[1];
        char f[ZPATH_MAX];
        if (pane_selected_entries(p, v, 1) == 1 && !p->rem && !p->arc && !search_foreign(p)) {
            pane_entry_path(p, v[0], f, sizeof(f));
            wallpaper_set(f);
        }
        break;
    }
    case CMD_NEXTTAB:    tab_cycle(p, 1); break;
    case CMD_PREVTAB:    tab_cycle(p, -1); break;
    case CMD_SELALL:     pane_select_all(p, TRUE); gui_update_status(); break;
    case CMD_SELNONE:    pane_select_all(p, FALSE); gui_update_status(); break;
    case CMD_REFRESH:    pane_refresh(p, TRUE); places_refresh(); break;
    case CMD_TOGGLEINFO: toggle_info(); break;
    case CMD_UNSPLIT:    gui_set_split(SPLIT_NONE); break;
    case CMD_SPLITV:     gui_set_split(SPLIT_VERT); break;
    case CMD_SPLITH:     gui_set_split(SPLIT_HORIZ); break;
    case CMD_INSTALLTHEME: gui_pick_theme(); break;
    case CMD_THEMES:       themes_window(); break;
    case CMD_VIEW_LIST:
    case CMD_VIEW_ICONS: {
        int v = cmd == CMD_VIEW_ICONS ? VIEW_ICONS : VIEW_LIST;
        if (p->view != v) {
            p->view = v;
            rebuild_panes();
        }
        break;
    }
    case CMD_ICONS_LARGER:  icon_zoom(1); break;
    case CMD_ICONS_SMALLER: icon_zoom(-1); break;
    case CMD_ICONS_NORMAL:  icon_zoom(0); break;
    case CMD_SPLIT_TOGGLE: gui_set_split(zsplit == SPLIT_NONE ? SPLIT_VERT : SPLIT_NONE); break;
    case CMD_SPLIT_ORIENT: gui_set_split(zsplit == SPLIT_HORIZ ? SPLIT_VERT : SPLIT_HORIZ); break;
    case CMD_SORT_NAME:  pane_set_sort(p, SORT_NAME); break;
    case CMD_SORT_SIZE:  pane_set_sort(p, SORT_SIZE); break;
    case CMD_SORT_TYPE:  pane_set_sort(p, SORT_TYPE); break;
    case CMD_SORT_DATE:  pane_set_sort(p, SORT_DATE); break;
    case CMD_BACK:       pane_back(p); break;
    case CMD_FWD:        pane_forward(p); break;
    case CMD_PARENT:     pane_parent(p); break;
    case CMD_HOME:       pane_go(p, "SYS:", TRUE); break;
    case CMD_COPY:       clip_set(p, FALSE); break;
    case CMD_CUT:        clip_set(p, TRUE); break;
    case CMD_PASTE:      fileops_paste(p); break;
    case CMD_DELETE:     fileops_delete(p); break;
    case CMD_TRASH:      fileops_trash(p); break;
    case CMD_INFO:       show_info(p); break;
    case CMD_HELP:       show_help(); break;
    case CMD_REQS:       deps_report(); break;
    case CMD_NEWVERSION: tool_run("ZorroUpdate", NULL); break;
    case CMD_WEBBROWSER: web_run(); break;
    case CMD_UNDO:       fileops_undo(); break;
    case CMD_BOOKMARK:   add_bookmark(p->virt ? "" : p->path); break;
    case CMD_RENAME:     fileops_rename(p); break;
    case CMD_MKDIR:      fileops_mkdir(p); break;
    case CMD_COPY_OTHER: fileops_copy_to_other(p, FALSE); break;
    case CMD_MOVE_OTHER: fileops_copy_to_other(p, TRUE); break;
    case CMD_COMPARE:    compare_window(); break;
    case CMD_PALETTE: {
        ULONG c;
        /* its list is the menu bar: that has to fit the rules as they are now */
        if (openwith_changed())
            menus_stale = TRUE;
        gui_menus_tick();
        if (menus_stale)                /* a menu is still in use */
            break;
        c = palette_pick(G->menus);
        return c ? gui_command(c) : TRUE;
    }
    case CMD_ABORT:      fileops_abort(); break;
    case CMD_PREVIEW:    toggle_preview(); break;
    case CMD_EXTRACT:    fileops_extract(p); break;
    case CMD_COMPRESS:   fileops_compress(p); break;
    case CMD_OPENWB:     pane_open_wb(p); break;
    case CMD_LEAVEOUT:   fileops_leave_out(p); break;
    case CMD_CONNECT: {
        static char url[ZPATH_MAX] = "ftp://";
        if (gui_ask("Zorro - Connect to Server", "Address (ftp://, sftp:// or smb://user@host/path):", url, sizeof(url)) && url[6])
            pane_go(p, url, TRUE);
        break;
    }
    case CMD_SWITCHPANE:
        if (zsplit != SPLIT_NONE) gui_set_active(zactive ^ 1);
        break;
    case CMD_ABOUT:
        gui_message("About Zorro",
            "Zorro " ZORRO_VERSION " (" ZORRO_DATE ")\n"
            "A modern file manager for AmigaOS 3.2\n\n"
            "Keys: Ctrl+L location, F5 reload, F3 split,\n"
            "Alt+Left/Right history, Backspace parent,\n"
            "Tab other pane, Ctrl+H icon files, Ctrl+Q quit,\n"
            "Ctrl+T new tab, Ctrl+W close tab, Ctrl+Tab next tab,\n"
            "Ctrl+F filter and search, Ctrl+Shift+P all commands");
        break;
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* keyboard                                                            */

#define K_UP      0x4C
#define K_DOWN    0x4D
#define K_RIGHT   0x4E
#define K_LEFT    0x4F
#define K_F1      0x50
#define K_DEL     0x46
#define K_BS      0x41
#define K_RET     0x44
#define K_ENTER   0x43
#define K_TAB     0x42
#define K_ESC     0x45
#define K_PGUP    0x48
#define K_PGDN    0x49
#define K_HOME    0x70
#define K_END     0x71
#define K_HELP    0x5F
#ifndef RAWKEY_WHEEL_UP
#define RAWKEY_WHEEL_UP    0x7A
#define RAWKEY_WHEEL_DOWN  0x7B
#define RAWKEY_WHEEL_LEFT  0x7C
#define RAWKEY_WHEEL_RIGHT 0x7D
#endif
#define NM_BUTTON_FOURTH   0x7E     /* NewMouse: back */
#define NM_BUTTON_FIFTH    0x7F     /* forward */


#define Q_SHIFT   (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)
#define Q_CTRL    IEQUALIFIER_CONTROL
#define Q_ALT     (IEQUALIFIER_LALT | IEQUALIFIER_RALT)
#define Q_AMIGA   (IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)

static UBYTE key_char(UWORD code, UWORD qual)
{
    struct InputEvent ie;
    UBYTE buf[4];
    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual & Q_SHIFT;
    if (MapRawKey(&ie, (STRPTR)buf, sizeof(buf), NULL) == 1)
        return buf[0];
    return 0;
}

static LONG page_rows(Pane *p)
{
    ULONG vis = 10;
    struct Gadget *g = (struct Gadget *)p->lb;
    struct TextFont *tf = zwin->RPort->Font;
    if (p->grid)
        return grid_page(p);
    if (g && tf && g->Height > 0)
        vis = g->Height / ((tf->tf_YSize > ZICONH ? tf->tf_YSize : ZICONH) + 1);
    return vis > 2 ? vis - 2 : 1;
}

BOOL gui_rawkey(UWORD code, UWORD qual)
{
    Pane *p = &zpane[zactive];
    BOOL shift = (qual & Q_SHIFT) != 0;
    BOOL ctrl = (qual & Q_CTRL) != 0;
    BOOL alt = (qual & Q_ALT) != 0;
    BOOL ramiga = (qual & Q_AMIGA) != 0;
    UBYTE ch;

    if (code & IECODE_UP_PREFIX)
        return TRUE;

    /* function keys */
    if (code >= K_F1 && code <= K_F1 + 9) {
        int f = code - K_F1 + 1;
        if (f == 4 && alt)       return gui_command(CMD_CLOSE);
        if (f == 5 && shift)     return gui_command(CMD_COPY_OTHER);
        if (f == 6 && shift)     return gui_command(CMD_MOVE_OTHER);
        if (f == 2)              return gui_command(CMD_RENAME);
        if (f == 5)              return gui_command(CMD_REFRESH);
        if (f == 3 && ctrl)      return gui_command(CMD_SPLIT_ORIENT);
        if (f == 3)              return gui_command(CMD_SPLIT_TOGGLE);
        if (f == 1)              return gui_command(CMD_ABOUT);
        return TRUE;
    }

    switch (code) {
    case K_UP:
        if (alt) return gui_command(CMD_PARENT);
        pane_move_cursor(p, p->grid ? -grid_cols(p) : -1, shift); gui_update_status(); return TRUE;
    case K_DOWN:
        if (alt) { pane_open_selected(p); return TRUE; }
        pane_move_cursor(p, p->grid ? grid_cols(p) : 1, shift); gui_update_status(); return TRUE;
    case K_LEFT:
        if (alt) return gui_command(CMD_BACK);
        if (p->grid) { pane_move_cursor(p, -1, shift); gui_update_status(); }
        return TRUE;
    case K_RIGHT:
        if (alt) return gui_command(CMD_FWD);
        if (p->grid) { pane_move_cursor(p, 1, shift); gui_update_status(); }
        return TRUE;
    case RAWKEY_WHEEL_UP:       /* a wheel the gadget under it did not take */
    case RAWKEY_WHEEL_DOWN:
    {
        Pane *wp = pane_under_mouse();
        LONG d = code == RAWKEY_WHEEL_UP ? -1 : 1;
        if (shift)
            wheel_side(wp, d);
        else if (ctrl && wp && wp->grid)
            icon_zoom(-d);
        else
            wheel_scroll(wp, d);
        return TRUE;
    }
    case RAWKEY_WHEEL_LEFT:
    case RAWKEY_WHEEL_RIGHT:
        wheel_side(pane_under_mouse(), code == RAWKEY_WHEEL_LEFT ? -1 : 1);
        return TRUE;
    case NM_BUTTON_FOURTH:      /* the mouse's back and forward buttons */
    case NM_BUTTON_FIFTH: {
        Pane *mp = pane_under_mouse();
        if (mp && mp != p)
            gui_set_active(mp->id);
        return gui_command(code == NM_BUTTON_FOURTH ? CMD_BACK : CMD_FWD);
    }
    case K_PGUP:
        if (ctrl) return gui_command(CMD_PREVTAB);
        pane_move_cursor(p, -page_rows(p), shift); gui_update_status(); return TRUE;
    case K_PGDN:
        if (ctrl) return gui_command(CMD_NEXTTAB);
        pane_move_cursor(p, page_rows(p), shift); gui_update_status(); return TRUE;
    case K_HOME:
        if (alt) return gui_command(CMD_HOME);
        pane_move_cursor(p, -0x7FFF, shift); gui_update_status(); return TRUE;
    case K_END:   pane_move_cursor(p, 0x7FFF, shift); gui_update_status(); return TRUE;
    case K_RET:
    case K_ENTER:
        if (alt) return gui_command(CMD_INFO);
        return gui_command(shift ? CMD_OPENWB : CMD_OPEN);
    case K_HELP:  return gui_command(CMD_HELP);
    case K_BS:    return gui_command(CMD_PARENT);
    case K_TAB:
        if (ctrl) return gui_command(shift ? CMD_PREVTAB : CMD_NEXTTAB);
        return gui_command(CMD_SWITCHPANE);
    case K_ESC:
        G->tabuf[0] = 0;
        if (zjob) return gui_command(CMD_ABORT);
        if (search_running(p)) {
            search_stop(p);
            gui_update_status();
            return TRUE;
        }
        if (p->fshow || p->filter[0]) {
            filter_close(p);
            return TRUE;
        }
        return gui_command(CMD_SELNONE);
    case K_DEL:   return gui_command(shift ? CMD_DELETE : CMD_TRASH);
    }

    ch = key_char(code, qual);
    if (!ch)
        return TRUE;

    if (ctrl || ramiga) {
        if (ch >= 'A' && ch <= 'Z') ch += 32;
        switch (ch) {
        case 'a': return gui_command(CMD_SELALL);
        case 'c': return gui_command(CMD_COPY);
        case 'x': return gui_command(CMD_CUT);
        case 'v': return gui_command(CMD_PASTE);
        case 'z': return gui_command(CMD_UNDO);
        case 'n': return gui_command(shift || ramiga ? CMD_MKDIR : CMD_NEWWINDOW);
        case 'h': return gui_command(CMD_TOGGLEINFO);
        case 'p': return gui_command(shift ? CMD_PALETTE : CMD_PREVIEW);
        case 'l': return gui_command(CMD_LOCATION);
        case 'r': return gui_command(CMD_REFRESH);
        case 'q': return gui_command(CMD_QUIT);
        case 'w': return gui_command(CMD_CLOSETAB);
        case 't': return gui_command(CMD_NEWTAB);
        case 'f': return gui_command(CMD_FIND);
        case 'k': return gui_command(CMD_CONNECT);
        case '1': return gui_command(CMD_VIEW_LIST);
        case '2': return gui_command(CMD_VIEW_ICONS);
        case '+': case '=': return gui_command(CMD_ICONS_LARGER);
        case '-': return gui_command(CMD_ICONS_SMALLER);
        case '0': return gui_command(CMD_ICONS_NORMAL);
        }
        return TRUE;
    }
    if (alt)
        return TRUE;

    /* typeahead: letters typed within a second build a prefix */
    if (ch > 32) {
        ULONG len = strlen(G->tabuf);
        if (zticks - G->talast > 10)
            len = 0;
        G->talast = zticks;
        if (len < sizeof(G->tabuf) - 1) {
            G->tabuf[len] = ch;
            G->tabuf[len + 1] = 0;
        }
        pane_typeahead(p, G->tabuf);
        gui_update_status();
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* IDCMP results                                                       */

/* ------------------------------------------------------------------ */
/* drag and drop                                                       */

static void drag_end(void)
{
    if (G->dragsrc) {
        int i;
        places_highlight(-1);
        for (i = 0; i < ZPANES; i++)
            tabbar_target(&zpane[i], -1);
    }
    G->dragsrc = NULL;
    if (!zwin)
        return;
    if (G->busy > 0)
        SetWindowPointer(zwin, WA_BusyPointer, TRUE, WA_PointerDelay, TRUE, TAG_DONE);
    else
        SetWindowPointer(zwin, TAG_DONE);
}

static void drag_start(Pane *p)
{
    if (!pane_selected_count(p))
        return;
    if (p->virt == VIRT_DEVICES) {
        gui_flash("Open a drive to drag its files");
        return;
    }
    G->dragsrc = p;
    if (dnd_pointer())
        SetWindowPointer(zwin, WA_Pointer, (ULONG)dnd_pointer(), TAG_DONE);
    gui_flash("Let go on a pane, a folder, Places or the desktop (Shift: move)");
}

static BOOL in_gadget(Object *o, WORD x, WORD y)
{
    struct Gadget *g = (struct Gadget *)o;
    return g && x >= g->LeftEdge && y >= g->TopEdge &&
           x < g->LeftEdge + g->Width && y < g->TopEdge + g->Height;
}

/* the pane of the current window under the pointer, else the active one */
static Pane *pane_under_mouse(void)
{
    int i;
    if (zwin)
        for (i = 0; i < ZPANES; i++) {
            Pane *p = &zpane[i];
            WORD x = zwin->MouseX, y = zwin->MouseY;
            if (zsplit == SPLIT_NONE && i != zactive)
                continue;
            if (in_gadget(p->lb, x, y) || in_gadget(p->grid, x, y) || in_gadget(p->gscroll, x, y))
                return p;
        }
    return &zpane[zactive];
}

/* scroll a pane by d notches of the wheel */
static void wheel_scroll(Pane *p, LONG d)
{
    if (!p)
        return;
    if (p->grid)
        grid_scroll(p, d);
    else if (p->lb) {
        LONG top = 0, total = 0;
        GetAttr(LISTBROWSER_Top, p->lb, (ULONG *)&top);
        GetAttr(LISTBROWSER_TotalNodes, p->lb, (ULONG *)&total);
        top += d * 3;
        if (top > total - 1) top = total - 1;
        if (top < 0) top = 0;
        SetGadgetAttrs((struct Gadget *)p->lb, zwin, NULL, LISTBROWSER_Top, top, TAG_DONE);
    }
}

/* scroll a list sideways by d notches: Shift+wheel, or a wheel that tilts */
static void wheel_side(Pane *p, LONG d)
{
    LONG left;
    if (p && p->lb && (left = dnd_list_left(p->lb, d)) >= 0)
        SetGadgetAttrs((struct Gadget *)p->lb, zwin, NULL, LISTBROWSER_Left, left, TAG_DONE);
}

/* another size for the icons, in all windows */
static void icon_zoom(int dir)
{
    ZWinCtx *cur = zcur, *c;
    char msg[40];
    int i;
    if (grid_zoom(dir)) {
        FOR_WINDOWS(c) {
            zcur = c;
            for (i = 0; i < ZPANES; i++) {
                grid_thumbs_drop(&zpane[i]);    /* they are of another size */
                if (zpane[i].grid)
                    grid_show(&zpane[i], zpane[i].cursor);
            }
        }
        zcur = cur;
        prefs_save();
    }
    snprintf(msg, sizeof(msg), "Icon size: %ld%%", (long)(zprefs.iconsize ? zprefs.iconsize : 100));
    gui_flash(msg);
}

/* the entry under the pointer in pane p, or NULL */
static ZEntry *entry_under_mouse(Pane *p)
{
    LONG idx = -1;
    struct Node *n;
    ZEntry *e = NULL;
    if (!zwin)
        return NULL;
    if (p->grid)
        idx = grid_hit(p, zwin->MouseX, zwin->MouseY);
    else if (p->lb)
        idx = dnd_list_hit(p, zwin->MouseX, zwin->MouseY);
    if (idx < 0)
        return NULL;
    for (n = p->lbnodes.lh_Head; n->ln_Succ && idx > 0; n = n->ln_Succ)
        idx--;
    if (n->ln_Succ)
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, TAG_DONE);
    return e;
}

/* middle click on a folder: open it in a new tab, behind the current one,
 * as web browsers and Thunar do */
static void middle_click(void)
{
    Pane *p = pane_under_mouse();
    ZEntry *e = p ? entry_under_mouse(p) : NULL;
    char path[ZPATH_MAX];
    int i, k;
    /* on a tab: close it */
    for (i = 0; i < ZPANES; i++)
        if ((k = tabbar_hit(&zpane[i], zwin->MouseX, zwin->MouseY)) >= 0) {
            gui_set_active(i);
            tab_close(&zpane[i], k);
            return;
        }
    if (!e || !(e->dtype > 0 || e->kind == KIND_DIR || e->kind == KIND_LINKDIR || e->kind == KIND_VOLUME))
        return;
    pane_entry_path(p, e, path, sizeof(path));
    if (tab_new(p, path, FALSE))
        gui_flash("Opened in a new tab (Ctrl+Tab shows it)");
}

/* ------------------------------------------------------------------ */
/* right-click menus                                                   */

/* the pane at window position x,y, or NULL (not the fallback of
 * pane_under_mouse) */
static Pane *pane_at(WORD x, WORD y)
{
    int i;
    for (i = 0; i < ZPANES; i++) {
        Pane *p = &zpane[i];
        if (zsplit == SPLIT_NONE && i != zactive)
            continue;
        if (in_gadget(p->lb, x, y) || in_gadget(p->grid, x, y))
            return p;
    }
    return NULL;
}

/* Over a pane the right button opens Zorro's menu, elsewhere (toolbar,
 * title bar) the menu bar as usual; over Places its own menu. RMBTRAP
 * follows the pointer.
 * Changing that flag directly is allowed (under Forbid). */
static void rmb_track(void)
{
    BOOL want, have;
    if (!zwin)
        return;
    want = pane_at(zwin->MouseX, zwin->MouseY) != NULL ||
           places_hit(zcur, zwin->MouseX, zwin->MouseY) != -1 ||
           desktop_icon_at(zscr->MouseX, zscr->MouseY);
    have = (zwin->Flags & WFLG_RMBTRAP) != 0;
    if (want == have)
        return;
    Forbid();
    if (want)
        zwin->Flags |= WFLG_RMBTRAP;
    else
        zwin->Flags &= ~WFLG_RMBTRAP;
    Permit();
}

enum { CX_OW0 = 0x6f00, CX_OWHERE0 = 0x6f40,
       CX_NEWWIN = 0x7000, CX_OTHERPANE, CX_SHELL, CX_NEWTAB, CX_REVEAL,
       CX_PL_OPEN, CX_PL_PASTE, CX_PL_INFO, CX_PL_FORMAT,
       CX_PL_ADDBM, CX_PL_RMBM, CX_PL_UP, CX_PL_DOWN, CX_PL_RELOAD };

#define ADD(l, k, c, f) do { if (n < CTX_MAX) { it[n].label = (l); it[n].key = (k); \
                             it[n].cmd = (c); it[n].flags = (f); it[n].sub = NULL; n++; } } while (0)
#define SEP() do { if (n && !(it[n - 1].flags & CTX_SEP)) ADD("", NULL, 0, CTX_SEP); } while (0)

/* a Shell in the pane's folder (it inherits our current directory) */
static void open_shell(const char *path)
{
    BPTR lk, old, nil;
    if (!(lk = Lock((STRPTR)path, SHARED_LOCK)))
        return;
    old = CurrentDir(lk);
    nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
    if (SystemTags((STRPTR)"NewShell WINDOW \"CON:40/40/640/200/Zorro Shell/AUTO/CLOSE\"",
                   SYS_Input, (ULONG)nil, SYS_Output, 0, SYS_Asynch, TRUE,
                   NP_StackSize, 16384, TAG_DONE) == -1 && nil)
        Close(nil);
    CurrentDir(old);
    UnLock(lk);
}

/* the user's items, with their sub-menus; returns the new count */
static int add_rules(CtxItem *it, int n, ULONG base, const char **labels, int m)
{
    static CtxItem sub[OPENWITH_MAX];
    static char group[OPENWITH_MAX][40];
    const char *item[OPENWITH_MAX];
    BOOL in[OPENWITH_MAX], used[OPENWITH_MAX];
    int i, j, k = 0;
    for (i = 0; i < m; i++) {
        in[i] = label_split(labels[i], group[i], sizeof(group[i]), &item[i]);
        used[i] = FALSE;
    }
    for (i = 0; i < m && n < CTX_MAX; i++) {
        if (used[i])
            continue;
        if (!in[i]) {
            ADD(item[i], NULL, base + i, 0);
            continue;
        }
        ADD(group[i], NULL, 0, 0);
        it[n - 1].sub = &sub[k];
        it[n - 1].nsub = 0;
        for (j = i; j < m; j++)
            if (in[j] && !used[j] && !Stricmp((STRPTR)group[i], (STRPTR)group[j])) {
                memset(&sub[k], 0, sizeof(sub[k]));
                sub[k].label = item[j];
                sub[k++].cmd = base + j;
                it[n - 1].nsub++;
                used[j] = TRUE;
            }
    }
    return n;
}

static void context_menu(Pane *p)
{
    CtxItem it[CTX_MAX], sortit[4];
    int n = 0;
    LONG idx = -1;
    ZEntry *e = NULL;
    ULONG cmd, nsel;
    BOOL local = !p->rem && !p->arc && !p->virt;
    BOOL split = zsplit != SPLIT_NONE;
    WORD mx = zwin->MouseX, my = zwin->MouseY;

    if (p->id != zactive)
        gui_set_active(p->id);
    if (p->grid)
        idx = grid_hit(p, mx, my);
    else if (p->lb)
        idx = dnd_list_hit(p, mx, my);
    if (idx >= 0) {
        struct Node *nd;
        LONG k = idx;
        for (nd = p->lbnodes.lh_Head; nd->ln_Succ && k > 0; nd = nd->ln_Succ)
            k--;
        if (nd->ln_Succ)
            GetListBrowserNodeAttrs(nd, LBNA_UserData, (ULONG)&e, TAG_DONE);
        /* as elsewhere: a row outside the selection becomes the selection */
        if (e && !pane_row_selected(p, idx))
            pane_select_only(p, idx);
        gui_update_status();
    }
    nsel = pane_selected_count(p);

    if (e) {
        BOOL dir = e->dtype > 0 || e->kind == KIND_DIR || e->kind == KIND_LINKDIR || e->kind == KIND_VOLUME;
        ADD("Open", "Return", CMD_OPEN, 0);
        if (p->virt == VIRT_SEARCH && e->target)
            ADD("Open Containing Folder", NULL, CX_REVEAL, nsel == 1 ? 0 : CTX_OFF);
        if (dir) {
            ADD("Open in New Tab", "Middle click", CX_NEWTAB, nsel == 1 ? 0 : CTX_OFF);
            ADD("Open in New Window", NULL, CX_NEWWIN, nsel == 1 ? 0 : CTX_OFF);
            if (split)
                ADD("Open in Other Pane", NULL, CX_OTHERPANE, nsel == 1 ? 0 : CTX_OFF);
        } else
            ADD("Open with Workbench", "Shift+Return", CMD_OPENWB, local ? 0 : CTX_OFF);
        {
            /* Open With rules and your own items for what is selected */
            const char *ow[OPENWITH_MAX];
            int m = openwith_items(p, FALSE, ow, OPENWITH_MAX);
            if (!dir || m) {
                SEP();
                n = add_rules(it, n, CX_OW0, ow, m);
                if (!dir)
                    ADD("Open With...", NULL, CMD_OPENWITH,
                        p->rem || p->arc || p->virt == VIRT_DEVICES || search_foreign(p) ? CTX_OFF : 0);
            }
        }
        if (e->kind == KIND_IMAGE)
            ADD("Set as Wallpaper", NULL, CMD_WALLPAPER, nsel == 1 && !p->rem && !p->arc && !search_foreign(p) ? 0 : CTX_OFF);
        SEP();
        ADD("Cut", "Ctrl+X", CMD_CUT, p->virt || p->arc ? CTX_OFF : 0);
        ADD("Copy", "Ctrl+C", CMD_COPY, p->virt == VIRT_DEVICES ? CTX_OFF : 0);
        if (split) {
            ADD("Copy to Other Pane", "Shift+F5", CMD_COPY_OTHER, p->virt == VIRT_DEVICES ? CTX_OFF : 0);
            ADD("Move to Other Pane", "Shift+F6", CMD_MOVE_OTHER, p->virt || p->arc ? CTX_OFF : 0);
        }
        SEP();
        ADD("Rename...", "F2", CMD_RENAME, !p->virt && !p->arc ? 0 : CTX_OFF);
        ADD("Move to Trash", "Del", CMD_TRASH, local ? 0 : CTX_OFF);
        ADD("Delete...", "Shift+Del", CMD_DELETE, p->virt || p->arc ? CTX_OFF : 0);
        SEP();
        if (e->kind == KIND_ARCHIVE || e->kind == KIND_DISKIMAGE)
            ADD("Extract Here", NULL, CMD_EXTRACT, local ? 0 : CTX_OFF);
        ADD("Compress...", NULL, CMD_COMPRESS, local ? 0 : CTX_OFF);
        ADD("Leave Out on Desktop", NULL, CMD_LEAVEOUT, local ? 0 : CTX_OFF);
        SEP();
        ADD("Information...", "Alt+Return", CMD_INFO, local ? 0 : CTX_OFF);
    } else {
        ADD("Back", "Alt+Left", CMD_BACK, p->hpos > 0 ? 0 : CTX_OFF);
        ADD("Forward", "Alt+Right", CMD_FWD, p->hpos < p->hcount - 1 ? 0 : CTX_OFF);
        ADD("Parent Folder", "Backspace", CMD_PARENT, 0);
        SEP();
        ADD("New Tab", "Ctrl+T", CMD_NEWTAB, 0);
        ADD("Close Tab", "Ctrl+W", CMD_CLOSETAB, p->ntabs > 1 ? 0 : CTX_OFF);
        SEP();
        ADD("New Folder...", "Ctrl+Shift+N", CMD_MKDIR, p->virt || p->arc ? CTX_OFF : 0);
        ADD("Paste", "Ctrl+V", CMD_PASTE, clip_count() && !p->virt && !p->arc ? 0 : CTX_OFF);
        ADD(fileops_undo_text() ? fileops_undo_text() : "Undo", "Ctrl+Z", CMD_UNDO, fileops_undo_text() ? 0 : CTX_OFF);
        SEP();
        ADD("Select All", "Ctrl+A", CMD_SELALL, 0);
        ADD("Find...", "Ctrl+F", CMD_FIND, 0);
        ADD("Reload", "F5", CMD_REFRESH, 0);
        SEP();
        ADD("View as List", "Ctrl+1", CMD_VIEW_LIST, p->grid ? CTX_CHECKABLE : CTX_CHECKED);
        ADD("View as Icons", "Ctrl+2", CMD_VIEW_ICONS, p->grid ? CTX_CHECKED : CTX_CHECKABLE);
        ADD("Show Icon Files", "Ctrl+H", CMD_TOGGLEINFO, p->showinfo ? CTX_CHECKED : CTX_CHECKABLE);
        ADD("Split View", "F3", CMD_SPLIT_TOGGLE, split ? CTX_CHECKED : CTX_CHECKABLE);
        SEP();
        {
            static const char *by[4] = { "Name", "Size", "Type", "Date" };
            int k;
            memset(sortit, 0, sizeof(sortit));
            for (k = 0; k < 4; k++) {
                sortit[k].label = by[k];
                sortit[k].cmd = CMD_SORT_NAME + k;
                sortit[k].flags = p->sortby == SORT_NAME + k ? CTX_CHECKED : CTX_CHECKABLE;
            }
            ADD("Sort by", NULL, 0, 0);
            it[n - 1].sub = sortit;
            it[n - 1].nsub = 4;
        }
        if (split)
            ADD("Compare and Sync Folders...", NULL, CMD_COMPARE, 0);
        if (local) {
            const char *ow[OPENWITH_MAX];
            int m = openwith_items(p, TRUE, ow, OPENWITH_MAX);
            SEP();
            ADD("Open Shell Here", NULL, CX_SHELL, 0);
            n = add_rules(it, n, CX_OWHERE0, ow, m);
        }
    }

    cmd = ctxmenu_run(zwin, zscr->MouseX, zscr->MouseY, it, n);
    if (cmd >= CX_OW0 && cmd < CX_OW0 + OPENWITH_MAX) {
        openwith_run(p, cmd - CX_OW0, FALSE);
        return;
    }
    if (cmd >= CX_OWHERE0 && cmd < CX_OWHERE0 + OPENWITH_MAX) {
        openwith_run(p, cmd - CX_OWHERE0, TRUE);
        return;
    }
    switch (cmd) {
    case 0:
        break;
    case CX_NEWWIN:
    case CX_NEWTAB:
    case CX_OTHERPANE: {
        char path[ZPATH_MAX];
        pane_entry_path(p, e, path, sizeof(path));
        if (cmd == CX_NEWTAB)
            tab_new(p, path, TRUE);
        else if (cmd == CX_NEWWIN)
            gui_new_window(path, FALSE);
        else {
            Pane *o = &zpane[p->id ^ 1];
            pane_go(o, path, TRUE);
            gui_set_active(o->id);
        }
        break;
    }
    case CX_SHELL:
        open_shell(p->path);
        break;
    case CX_REVEAL: {
        char full[ZPATH_MAX];
        xstrlcpy(full, e->target, sizeof(full));
        pane_reveal(p, full);
        break;
    }
    default:
        gui_command(cmd);
        break;
    }
}
/* bookmark the active pane's folder */
static void add_bookmark(const char *path)
{
    char msg[ZPATH_MAX + 40];
    int r;
    if (!path[0] || zpane[zactive].arc) {
        gui_flash("Open a drive or folder to bookmark it");
        return;
    }
    r = places_bookmark_add(path);
    snprintf(msg, sizeof(msg), r > 0 ? "Bookmarked %s" : r == 0 ? "%s is bookmarked already" :
             "Could not save the bookmark", path);
    gui_flash(msg);
}

/* right button on the Places list: the row under the pointer, or the
 * list itself (empty space, section headers) */
static void places_menu(void)
{
    CtxItem it[CTX_MAX];
    int n = 0, kind;
    LONG idx, bpos = -1, bcount = 0;
    char path[ZPATH_MAX], label[40];
    Pane *p = &zpane[zactive];
    BOOL split = zsplit != SPLIT_NONE, remote, virt, local;
    ULONG cmd;

    idx = places_hit(zcur, zwin->MouseX, zwin->MouseY);
    kind = places_kind(zcur, idx, path, sizeof(path), label, sizeof(label));
    remote = url_is_remote(path);
    virt = !strncmp(path, "desktop:", 8) || !strncmp(path, "devices:", 8);
    local = path[0] && !remote && !virt;
    if (path[0])
        places_highlight(idx);

    if (path[0]) {
        ADD("Open", NULL, CX_PL_OPEN, 0);
        ADD("Open in New Window", NULL, CX_NEWWIN, 0);
        if (split)
            ADD("Open in Other Pane", NULL, CX_OTHERPANE, 0);
        SEP();
        ADD("Paste Here", NULL, CX_PL_PASTE, clip_count() && !virt ? 0 : CTX_OFF);
        if (local) {
            ADD("Open Shell Here", NULL, CX_SHELL, 0);
            ADD("Information...", NULL, CX_PL_INFO, 0);
        }
        if (kind == PLK_VOLUME)
            ADD("Format Disk...", NULL, CX_PL_FORMAT, 0);
        SEP();
        if (kind == PLK_BOOKMARK) {
            bpos = places_bookmark_pos(path, &bcount);
            ADD("Move Up", NULL, CX_PL_UP, bpos > 0 ? 0 : CTX_OFF);
            ADD("Move Down", NULL, CX_PL_DOWN, bpos >= 0 && bpos < bcount - 1 ? 0 : CTX_OFF);
            ADD("Remove Bookmark", NULL, CX_PL_RMBM, 0);
        } else if (!virt)
            ADD("Add to Bookmarks", NULL, CX_PL_ADDBM, 0);
    } else {
        ADD("Bookmark Current Folder", "Amiga+D", CMD_BOOKMARK,
            p->virt || p->arc ? CTX_OFF : 0);
        ADD("Reload Places", NULL, CX_PL_RELOAD, 0);
    }

    cmd = ctxmenu_run(zwin, zscr->MouseX, zscr->MouseY, it, n);
    places_highlight(-1);
    switch (cmd) {
    case 0:
        break;
    case CX_PL_OPEN:
        pane_go(p, path, TRUE);
        break;
    case CX_NEWWIN:
        gui_new_window(path, FALSE);
        break;
    case CX_OTHERPANE: {
        Pane *o = &zpane[zactive ^ 1];
        pane_go(o, path, TRUE);
        gui_set_active(o->id);
        break;
    }
    case CX_PL_PASTE:  fileops_paste_to(path); break;
    case CX_SHELL:     open_shell(path); break;
    case CX_PL_INFO:   info_path(path); break;
    case CX_PL_FORMAT: desktop_format(path); break;
    case CX_PL_ADDBM:  add_bookmark(path); break;
    case CX_PL_RMBM:   places_bookmark_remove(path); break;
    case CX_PL_UP:     places_bookmark_move(path, -1); break;
    case CX_PL_DOWN:   places_bookmark_move(path, 1); break;
    case CX_PL_RELOAD: places_refresh(); break;
    default:
        gui_command(cmd);
        break;
    }
}
#undef ADD
#undef SEP

/* Workbench's Information window for a local path */
static void info_path(const char *path)
{
    char dir[ZPATH_MAX], icon[ZPATH_MAX];
    BPTR l;
    xstrlcpy(icon, path, sizeof(icon));
    lone_icon(icon);
    path = icon;
    xstrlcpy(dir, path, sizeof(dir));
    if (!path_parent(dir) || !path_file(path)[0]) {
        /* a volume: its root */
        if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
            WBInfo(l, (STRPTR)"", zscr);
            UnLock(l);
        }
    } else if ((l = Lock((STRPTR)dir, SHARED_LOCK))) {
        WBInfo(l, (STRPTR)path_file(path), zscr);
        UnLock(l);
    }
}

/* Information (Alt+Enter): Workbench's own window for the entry */
static void show_info(Pane *p)
{
    ULONG n = 0;
    char **v;
    if (p->rem || p->arc || p->virt == VIRT_DEVICES || search_foreign(p)) {
        gui_flash("Information works on local files");
        return;
    }
    if (!(v = fileops_selected(p, &n)) || !n) {
        fileops_free_paths(v, n);
        return;
    }
    info_path(v[0]);
    fileops_free_paths(v, n);
}

/* Help: the manual next to the program */
static void show_help(void)
{
    if (!OpenWorkbenchObjectA((STRPTR)"PROGDIR:Zorro.guide", NULL)) {
        BPTR nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
        if (SystemTags((STRPTR)"Run >NIL: SYS:Utilities/MultiView PROGDIR:Zorro.guide",
                       SYS_Input, (ULONG)nil, SYS_Output, 0, TAG_DONE) != 0)
            gui_message("Zorro", "The manual PROGDIR:Zorro.guide could not be opened.");
    }
}

/* where files let go at screen position sx,sy in window w would go.
 * FALSE: w is not a file manager window. TRUE with *tp NULL: it is, but
 * not over a pane. dest: the pane's folder or the folder under the
 * pointer. */
BOOL gui_drop_target(struct Window *w, WORD sx, WORD sy, char *dest, ULONG len, Pane **tp)
{
    ZWinCtx *c;
    int i;
    *tp = NULL;
    dest[0] = 0;
    FOR_WINDOWS(c) {
        WORD x, y;
        if (!w || c->win != w)
            continue;
        x = sx - w->LeftEdge;
        y = sy - w->TopEdge;
        for (i = 0; i < ZPANES; i++) {
            Pane *p = &c->pane[i];
            LONG idx = -1;
            if (c->split == SPLIT_NONE && i != c->active)
                continue;
            if (!in_gadget(p->lb, x, y) && !in_gadget(p->grid, x, y) &&
                !in_gadget(p->gscroll, x, y) && !in_gadget(p->header, x, y) &&
                !in_gadget(p->tabbar, x, y))
                continue;
            *tp = p;
            if (in_gadget(p->tabbar, x, y)) {
                /* on a tab: its folder; beside the tabs: the one shown */
                int k = tabbar_hit(p, x, y);
                tab_path(p, k >= 0 ? k : p->curtab, dest, len);
                return TRUE;
            }
            if (p->grid)
                idx = grid_hit(p, x, y);
            else if (p->lb)
                idx = dnd_list_hit(p, x, y);
            if (idx >= 0) {
                struct Node *n = p->lbnodes.lh_Head;
                ZEntry *e = NULL;
                while (idx-- > 0 && n->ln_Succ)
                    n = n->ln_Succ;
                if (n->ln_Succ)
                    GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, TAG_DONE);
                if (e && (e->dtype > 0 || e->kind == KIND_DIR || e->kind == KIND_LINKDIR ||
                          e->kind == KIND_VOLUME)) {
                    pane_entry_path(p, e, dest, len);
                    return TRUE;
                }
            }
            if (!p->virt)
                xstrlcpy(dest, p->path, len);
            return TRUE;
        }
        /* a row of the Places list: *tp stays NULL, dest its folder */
        if ((i = places_hit(c, x, y)) >= 0) {
            places_kind(c, i, dest, len, NULL, 0);
            if (!strncmp(dest, "desktop:", 8) || !strncmp(dest, "devices:", 8))
                dest[0] = 0;
        }
        return TRUE;
    }
    return FALSE;
}

/* folders let go on the Places list below its rows or on the
 * Bookmarks header become bookmarks; TRUE if that was the spot */
static BOOL drop_bookmarks(Pane *src, struct Window *w, WORD sx, WORD sy)
{
    ZWinCtx *c;
    ULONG added = 0;
    LONG idx;
    FOR_WINDOWS(c)
        if (c->win == w)
            break;
    if (!c)
        return FALSE;
    idx = places_hit(c, sx - w->LeftEdge, sy - w->TopEdge);
    if (idx != -2 && places_kind(c, idx, NULL, 0, NULL, 0) != PLK_BMHEADER)
        return FALSE;
    if (src->arc || src->virt == VIRT_DEVICES) {
        gui_flash("Only folders on a drive or server can be bookmarked");
        return TRUE;
    }
    {
        struct Node *nd;
        LONG k = 0;
        char path[ZPATH_MAX];
        for (nd = src->lbnodes.lh_Head; nd->ln_Succ; nd = nd->ln_Succ, k++) {
            ZEntry *e = NULL;
            if (!pane_row_selected(src, k))
                continue;
            GetListBrowserNodeAttrs(nd, LBNA_UserData, (ULONG)&e, TAG_DONE);
            if (!e || !(e->dtype > 0 || e->kind == KIND_DIR || e->kind == KIND_LINKDIR ||
                        e->kind == KIND_VOLUME))
                continue;
            pane_entry_path(src, e, path, sizeof(path));
            if (places_bookmark_add(path) > 0)
                added++;
        }
    }
    if (added) {
        char msg[48];
        snprintf(msg, sizeof(msg), "%ld bookmark%s added", (long)added, added == 1 ? "" : "s");
        gui_flash(msg);
    } else
        gui_flash("Let go folders here to bookmark them");
    return TRUE;
}

/* the dragged files let go at the pointer */
static void drag_drop(void)
{
    Pane *src = G->dragsrc, *tp = NULL;
    struct Screen *scr = zwin->WScreen;
    WORD sx = scr->MouseX, sy = scr->MouseY;
    struct Layer *ly;
    struct Window *w = NULL;
    char dest[ZPATH_MAX];
    ULONG qual = 0;
    BOOL move;

    GetAttr(WINDOW_Qualifier, zwinobj, &qual);
    move = (qual & Q_SHIFT) != 0;
    drag_end();

    LockLayerInfo(&scr->LayerInfo);
    if ((ly = WhichLayer(&scr->LayerInfo, sx, sy)))
        w = (struct Window *)ly->Window;
    UnlockLayerInfo(&scr->LayerInfo);
    if (!w)
        return;

    if (drop_bookmarks(src, w, sx, sy))
        return;
    if (gui_drop_target(w, sx, sy, dest, sizeof(dest), &tp)) {
        if (!tp) {
            /* on a Places row */
            if (dest[0] && Stricmp(dest, src->path)) {
                if (src->arc || src->virt)
                    move = FALSE;
                fileops_drop(src, dest, move);
            }
            return;
        }
        if (!dest[0]) {
            gui_flash("Open a drive or folder to put files there");
            return;
        }
        if (tp == src && !Stricmp(dest, src->path))
            return;                     /* back where they were */
        if (tp->arc && !Strnicmp(dest, tp->path, strlen(tp->path))) {
            gui_flash("This archive is read-only: copy files out of it instead");
            return;
        }
        if (src->arc || src->virt)
            move = FALSE;
        fileops_drop(src, dest, move);
        return;
    }
    {
        ULONG n = 0, s;
        char **v = fileops_selected(src, &n);
        if (!v || !n) {
            fileops_free_paths(v, n);
            return;
        }
        if (zdesk && w == zdesk)
            desktop_drop((const char **)v, n, sx, sy, move, !src->arc && !src->virt);
        else if ((s = wbp_appwindow(w)))
            wbp_send(s, 0, n, (const char **)v, sx - w->LeftEdge, sy - w->TopEdge);
        else
            gui_flash("Workbench windows don't take files from Zorro");
        fileops_free_paths(v, n);
    }
}

static void listbrowser_event(int i)
{
    Pane *p = &zpane[i];
    ULONG ev = 0, col = 0;

    if (zsplit != SPLIT_NONE && i != zactive)
        gui_set_active(i);
    GetAttr(LISTBROWSER_RelEvent, p->lb, &ev);
    {
        ULONG qual = 0;
        GetAttr(WINDOW_Qualifier, zwinobj, &qual);
        pane_clicked(p, (qual & Q_SHIFT) != 0);
    }
    switch (ev) {
    case LBRE_DOUBLECLICK:
        pane_open_selected(p);
        break;
    case LBRE_TITLECLICK:
        GetAttr(LISTBROWSER_RelColumn, p->lb, &col);
        if (col >= 1 && col <= 4)
            pane_set_sort(p, col - 1);
        break;
    default:
        gui_update_status();
        break;
    }
}

BOOL gui_handle(ULONG result, UWORD code)
{
    ULONG id = result & WMHI_GADGETMASK;

    switch (result & WMHI_CLASSMASK) {
    case WMHI_CLOSEWINDOW:
        return gui_hide();

    case WMHI_RAWKEY: {
        ULONG qual = 0;
        GetAttr(WINDOW_Qualifier, zwinobj, &qual);
        return gui_rawkey(code, (UWORD)qual);
    }

    case WMHI_MENUPICK: {
        UWORD num = code;
        if (G->dragsrc) {
            drag_end();             /* the menu button cancels a drag */
            break;
        }
        while (num != MENUNULL) {
            struct MenuItem *it = ItemAddress(G->menus, num);
            if (!it)
                break;
            num = it->NextSelect;
            if (!gui_command((ULONG)GTMENUITEM_USERDATA(it)))
                return FALSE;
        }
        break;
    }

    case WMHI_GADGETUP:
        if (id == GID_TOOLL || id == GID_TOOLR)
            id = toolbar_event(G->tools[id == GID_TOOLR]);
        switch (id) {
        case GID_BACK:    gui_command(CMD_BACK); break;
        case GID_FWD:     gui_command(CMD_FWD); break;
        case GID_UP:      gui_command(CMD_PARENT); break;
        case GID_HOME:    gui_command(CMD_HOME); break;
        case GID_REFRESH: gui_command(CMD_REFRESH); break;
        case GID_SPLIT:   gui_command(CMD_SPLIT_TOGGLE); break;
        case GID_HIDDEN:  gui_command(CMD_TOGGLEINFO); break;
        case GID_PATH: {
            STRPTR s = NULL;
            GetAttr(STRINGA_TextVal, G->pathstr, (ULONG *)&s);
            if (s && *s && strcmp(s, G->pathshown)) {
                /* a name typed with letters may be there in UTF-8 */
                char path[ZPATH_MAX];
                BPTR l;
                xstrlcpy(path, s, sizeof(path));
                ut_typed(path, sizeof(path), TRUE);
                if (strcmp(path, s) && !strstr(path, "://") && (l = Lock((STRPTR)path, SHARED_LOCK)))
                    UnLock(l);
                else
                    xstrlcpy(path, s, sizeof(path));
                pane_go(&zpane[zactive], path, TRUE);
            } else if (s && *s)
                pane_go(&zpane[zactive], zpane[zactive].path, TRUE);
            break;
        }
        case GID_PLACES: {
            char path[ZPATH_MAX];
            if (places_path(code, path, sizeof(path)))
                pane_go(&zpane[zactive], path, TRUE);
            SetGadgetAttrs((struct Gadget *)zplaces, zwin, NULL, LISTBROWSER_Selected, -1, TAG_DONE);
            break;
        }
        case GID_HDR0:
        case GID_HDR1:
            gui_set_active(id - GID_HDR0);
            break;
        case GID_FSTR0:
        case GID_FSTR1: {
            /* Return in the filter: Shift+Return searches the subfolders */
            Pane *fp = &zpane[id - GID_FSTR0];
            ULONG qual = 0;
            gui_set_active(fp->id);
            qual = held_qualifiers();
            if (qual & Q_SHIFT)
                filter_search(fp);
            else
                gui_filter_tick();
            break;
        }
        case GID_FTEXT0:
        case GID_FTEXT1: {
            Pane *fp = &zpane[id - GID_FTEXT0];
            STRPTR w = NULL;
            gui_set_active(fp->id);
            GetAttr(STRINGA_TextVal, fp->ftext, (ULONG *)&w);
            if (w && w[0])
                filter_search(fp);
            break;
        }
        case GID_FSRCH0:
        case GID_FSRCH1:
            gui_set_active(id - GID_FSRCH0);
            filter_search(&zpane[id - GID_FSRCH0]);
            break;
        case GID_FCLOSE0:
        case GID_FCLOSE1:
            gui_set_active(id - GID_FCLOSE0);
            filter_close(&zpane[id - GID_FCLOSE0]);
            break;
        case GID_TAB0:
        case GID_TAB1: {
            Pane *tp = &zpane[id - GID_TAB0];
            int a = 0, b = 0, ev = tabbar_event(tp, &a, &b);
            gui_set_active(tp->id);
            if (ev == TBE_SELECT)
                tab_select(tp, a);
            else if (ev == TBE_CLOSE)
                tab_close(tp, a);
            else if (ev == TBE_MOVE)
                tab_move(tp, a, b);
            break;
        }
        case GID_LB0:
        case GID_LB1:
            if (code == ZACTIVE_CODE) {
                gui_set_active(id - GID_LB0);
                gui_update_status();
                break;
            }
            if (code == ZCLICK_CODE) {
                /* a plain click on one of the selected rows: as elsewhere,
                 * it leaves just that row selected */
                Pane *cp = &zpane[id - GID_LB0];
                gui_set_active(id - GID_LB0);
                pane_select_only(cp, cp->gst.click_idx);
                gui_update_status();
                break;
            }
            if (code == ZSWEEP_CODE) {
                Pane *sp = &zpane[id - GID_LB0];
                gui_set_active(id - GID_LB0);
                sp->anchor = sp->gst.sweep_a;
                sp->cursor = sp->gst.sweep_b;
                gui_update_status();
                break;
            }
            if (code == ZDRAG_CODE) {
                Pane *dp = &zpane[id - GID_LB0];
                gui_set_active(id - GID_LB0);
                dnd_list_restore(dp);
                gui_update_status();
                drag_start(dp);
                break;
            }
            listbrowser_event(id - GID_LB0);
            break;
        case GID_GRID0:
        case GID_GRID1:
            if (zsplit != SPLIT_NONE && (int)(id - GID_GRID0) != zactive)
                gui_set_active(id - GID_GRID0);
            pane_grid_click(&zpane[id - GID_GRID0]);
            gui_update_status();
            if (grid_dragging(&zpane[id - GID_GRID0]))
                drag_start(&zpane[id - GID_GRID0]);
            break;
        case GID_GSCR0:
        case GID_GSCR1: {
            ULONG top = 0;
            Pane *gp = &zpane[id - GID_GSCR0];
            if (gp->gscroll) {
                GetAttr(SCROLLER_Top, gp->gscroll, &top);
                grid_scroll_to(gp, top);
            }
            break;
        }
        case GID_VLIST:  gui_command(CMD_VIEW_LIST); break;
        case GID_VGRID:  gui_command(CMD_VIEW_ICONS); break;
        }
        break;

    case WMHI_GADGETDOWN:
        /* a press anywhere in a pane makes it the active one */
        switch (id) {
        case GID_LB0: case GID_LB1:
            gui_set_active(id - GID_LB0);
            break;
        case GID_GRID0: case GID_GRID1:
            gui_set_active(id - GID_GRID0);
            break;
        case GID_GSCR0: case GID_GSCR1:
            gui_set_active(id - GID_GSCR0);
            break;
        }
        break;

    case WMHI_MOUSEMOVE:
        rmb_track();
        if (G->dragsrc && zwin) {
            /* show the Places row the files would go to */
            LONG r = places_hit(zcur, zwin->MouseX, zwin->MouseY);
            char path[16];
            if (r >= 0 && (places_kind(zcur, r, path, sizeof(path), NULL, 0) == PLK_HEADER ||
                           !path[0] || !strncmp(path, "desktop:", 8)))
                r = -1;
            places_highlight(r);
            for (r = 0; r < ZPANES; r++) {
                /* ... or the tab */
                int k = tabbar_hit(&zpane[r], zwin->MouseX, zwin->MouseY);
                if (k >= 0) {
                    char tpath[ZPATH_MAX];
                    tab_path(&zpane[r], k, tpath, sizeof(tpath));
                    if (!tpath[0])
                        k = -1;
                }
                tabbar_target(&zpane[r], k);
            }
        }
        break;

    case WMHI_MOUSEBUTTONS:
        if (code == MIDDLEDOWN && !G->dragsrc) {
            middle_click();
            break;
        }
        if (code == MENUDOWN && !G->dragsrc && zwin) {
            Pane *cp = pane_at(zwin->MouseX, zwin->MouseY);
            if (cp)
                context_menu(cp);
            else if (places_hit(zcur, zwin->MouseX, zwin->MouseY) != -1)
                places_menu();
            else if (desktop_icon_at(zscr->MouseX, zscr->MouseY))
                desktop_icon_menu(zscr->MouseX, zscr->MouseY);
            rmb_track();
            break;
        }
        if (G->dragsrc) {
            if (code == SELECTUP)
                drag_drop();
            else if (code == MENUDOWN || code == MENUUP) {
                drag_end();
                gui_update_status();
            }
        }
        break;

    case WMHI_ACTIVE:
        /* back from the text editor, perhaps with other rules */
        if (openwith_changed())
            menus_stale = TRUE;
        break;

    case WMHI_NEWSIZE:
        fit_columns();
        preview_resized();
        {
            int k;
            for (k = 0; k < ZPANES; k++)
                if (zpane[k].grid)
                    grid_show(&zpane[k], -1);
        }
        break;

    case WMHI_ICONIFY:
        RA_Iconify(zwinobj);
        zwin = NULL;
        break;

    case WMHI_UNICONIFY:
        zwin = RA_OpenWindow(zwinobj);
        if (!zwin)
            zcur->closing = TRUE;       /* no memory for it: only this one goes */
        break;
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* a small modal text requester                                        */

/* Esc in the text field: the field would keep the key, so this leaves a
 * mark and wakes the window's loop. It runs in input.device. (A password
 * field has the system's own hook.) */
static char *seen;                      /* the name as it will look (ask_common), or NULL */
static volatile BOOL ask_escaped;
static struct Task *ask_task;

static ULONG ask_hook(register struct Hook *h __asm("a0"), register struct SGWork *sgw __asm("a2"),
                      register ULONG *cmd __asm("a1"))
{
    (void)h;
    if (*cmd != SGH_KEY)
        return 0;
    if (sgw->IEvent && sgw->IEvent->ie_Code == K_ESC) {
        sgw->Actions &= ~(SGA_USE | SGA_BEEP);
        ask_escaped = TRUE;
        Signal(ask_task, SIGBREAKF_CTRL_E);
    } else if (seen)
        Signal(ask_task, SIGBREAKF_CTRL_E);     /* to draw it again */
    return ~0UL;
}

static struct Hook askhook = { { NULL, NULL }, (ULONG (*)())ask_hook, NULL, NULL };

/* A name in UTF-8 is typed in the letters of the keyboard; how it will look
 * is drawn below the field */
static ULONG seen_render(struct Hook *h, Object *o, struct gpRender *gpr)
{
    struct IBox *box = NULL;
    (void)h;
    GetAttr(SPACE_AreaBox, o, (ULONG *)&box);
    if (seen && box && box->Width > 0 && gpr && gpr->gpr_RPort) {
        struct RastPort *rp = gpr->gpr_RPort;
        LONG n = strlen(seen);
        SetAPen(rp, zdri->dri_Pens[BACKGROUNDPEN]);
        SetDrMd(rp, JAM1);
        RectFill(rp, box->Left, box->Top, box->Left + box->Width - 1, box->Top + box->Height - 1);
        SetAPen(rp, zdri->dri_Pens[TEXTPEN]);
        SetFont(rp, zdri->dri_Font);
        ut_prepare(zdri->dri_Font, seen, n);
        Move(rp, box->Left, box->Top + UT_UP(rp->TxHeight) + rp->TxBaseline + 1);
        ut_text(rp, seen, ut_fit(rp, seen, n, box->Width));
    }
    return 0;
}
static struct Hook seenhook = { { NULL, NULL }, (ULONG (*)())HookEntry, (ULONG (*)())seen_render, NULL };

static BOOL ask_common(const char *title, const char *prompt, char *buf, ULONG len, BOOL secret, BOOL name)
{
    char *look = NULL, *typed = NULL;
    BOOL wide = FALSE, raw = FALSE;
    Object *show = NULL;
    Object *wo, *str, *lay;
    struct Window *w;
    BOOL ok = FALSE, done = FALSE;

    if (name && (look = AllocVec(len * 2, MEMF_ANY))) {
        typed = look + len;
        xstrlcpy(look, buf, len);
        wide = ut_wide(buf, strlen(buf));
        raw = !ut_typable(buf, typed, len);     /* letters this keyboard has not got: byte for byte */
        if (raw)
            xstrlcpy(typed, buf, len);
        seen = look;
        show = SpaceObject,
            SPACE_MinHeight, UT_LINE(zdri->dri_Font->tf_YSize) + 2,
            SPACE_RenderHook, (ULONG)&seenhook,
            SPACE_Transparent, TRUE,
        End;
    }
    wo = WindowObject,
        WA_Title, (ULONG)title,
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_Activate, TRUE,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERWINDOW,
        WINDOW_RefWindow, (ULONG)zwin,
        WINDOW_ParentGroup, lay = VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_AddChild, str = StringObject,
                GA_ID, 1,
                GA_RelVerify, TRUE,
                STRINGA_TextVal, (ULONG)(typed ? typed : buf),
                STRINGA_MaxChars, len - 1,
                secret ? STRINGA_HookType : STRINGA_EditHook, secret ? SHK_PASSWORD : (ULONG)&askhook,
            End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)prompt, End,
            CHILD_MinWidth, 320,
            show ? LAYOUT_AddChild : TAG_IGNORE, (ULONG)show,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, ButtonObject, GA_ID, 2, GA_RelVerify, TRUE, GA_Text, (ULONG)"_OK", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, 3, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Cancel", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!wo) {
        seen = NULL;
        FreeVec(look);
        return FALSE;
    }
    gui_busy(TRUE);
    if ((w = RA_OpenWindow(wo))) {
        ULONG sig = 0;
        GetAttr(WINDOW_SigMask, wo, &sig);
        ask_escaped = FALSE;
        ask_task = FindTask(NULL);
        ActivateLayoutGadget((struct Gadget *)lay, w, NULL, (ULONG)str);
        while (!done) {
            ULONG r;
            UWORD code;
            gui_wait(sig | SIGBREAKF_CTRL_E, w);
            if (ask_escaped)
                break;
            if (show) {
                STRPTR s = NULL;
                GetAttr(STRINGA_TextVal, str, (ULONG *)&s);
                if (s && strcmp(s, typed)) {
                    xstrlcpy(typed, s, len);
                    xstrlcpy(look, s, len);
                    ut_typed(look, len, wide);
                    RefreshGList((struct Gadget *)show, w, NULL, 1);
                }
            }
            while ((r = RA_HandleInput(wo, &code)) != WMHI_LASTMSG) {
                switch (r & WMHI_CLASSMASK) {
                case WMHI_CLOSEWINDOW:
                    done = TRUE;
                    break;
                case WMHI_RAWKEY:
                    if (code == K_ESC) done = TRUE;
                    break;
                case WMHI_GADGETUP:
                    switch (r & WMHI_GADGETMASK) {
                    case 1:
                        /* Return in the string gadget; Tab just moves on */
                        if (code != 9) ok = done = TRUE;
                        break;
                    case 2: ok = done = TRUE; break;
                    case 3: done = TRUE; break;
                    }
                    break;
                }
            }
        }
        if (ok) {
            STRPTR s = NULL;
            GetAttr(STRINGA_TextVal, str, (ULONG *)&s);
            if (s) {
                xstrlcpy(buf, s, len);
                if (name)
                    ut_typed(buf, len, wide);
            }
        }
    }
    seen = NULL;
    DisposeObject(wo);
    FreeVec(look);
    gui_wait_done();
    gui_busy(FALSE);
    return ok;
}

BOOL gui_ask(const char *title, const char *prompt, char *buf, ULONG len)
{
    return ask_common(title, prompt, buf, len, FALSE, FALSE);
}

BOOL gui_ask_name(const char *title, const char *prompt, char *buf, ULONG len)
{
    return ask_common(title, prompt, buf, len, FALSE, TRUE);
}

BOOL gui_ask_secret(const char *title, const char *prompt, char *buf, ULONG len)
{
    return ask_common(title, prompt, buf, len, TRUE, FALSE);
}

/* SSH host key prompt; called from any task */
BOOL gui_confirm_hostkey(const char *host, const char *keytype, const char *fingerprint, BOOL changed)
{
    /* another task: the window could be closed under the question */
    struct Window *ref = FindTask(NULL) == guitask ? zwin : NULL;
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"Zorro - Server identity", NULL, NULL };
    if (changed) {
        es.es_TextFormat = (STRPTR)"WARNING: the identity of \"%s\" has CHANGED!\n\n"
                                   "Someone may be intercepting the connection,\n"
                                   "or the server was reinstalled.\n\n"
                                   "New %s key: %s\n\n"
                                   "Zorro will not connect. If the change is expected,\n"
                                   "remove the old key from ENVARC:Zorro/known_hosts.";
        es.es_GadgetFormat = (STRPTR)"OK";
        gui_easy(ref, &es, NULL, (ULONG)host, (ULONG)keytype, (ULONG)fingerprint);
        return FALSE;
    }
    es.es_TextFormat = (STRPTR)"This is the first connection to \"%s\".\n\n"
                               "Its %s key fingerprint is:\n%s\n\n"
                               "Trust this server and remember it?";
    es.es_GadgetFormat = (STRPTR)"Trust|Cancel";
    return gui_easy(ref, &es, NULL, (ULONG)host, (ULONG)keytype, (ULONG)fingerprint) == 1;
}

/* ------------------------------------------------------------------ */
/* settings                                                            */

void gui_save_state(void)
{
    int i;
    if (!zcur->gui) {               /* no window: nothing of one to keep */
        prefs_save();
        return;
    }
    /* maximized: keep the normal box that was saved */
    if (zwin && !(zwin->Flags & WFLG_ZOOMED)) {
        zprefs.x = zwin->LeftEdge;
        zprefs.y = zwin->TopEdge;
        zprefs.w = zwin->Width;
        zprefs.h = zwin->Height;
    }
    zprefs.split = zsplit;
    zprefs.preview = zpreview_on;
    zprefs.showinfo = zpane[0].showinfo;
    for (i = 0; i < ZPANES; i++) {
        Pane *p = &zpane[i];
        zprefs.view[i] = p->view;
        zprefs.sort[i] = p->sortby;
        zprefs.rev[i] = p->sortrev;
        /* only real folders: not servers, archives or mounted images */
        BOOL mounted = (p->path[0] == 'D' || p->path[0] == 'd') && (p->path[1] == 'A' || p->path[1] == 'a') &&
                       p->path[2] >= '0' && p->path[2] <= '9' && p->path[3] == ':';
        if (p->path[0] && !p->rem && !p->arc && !mounted)
            xstrlcpy(zprefs.path[i], p->path, sizeof(zprefs.path[i]));
    }
    prefs_save();
}
