/*
 * Zorro - a modern file manager for AmigaOS 3.2+
 * Shared definitions.
 */
#ifndef ZORRO_H
#define ZORRO_H

#include <exec/types.h>
#include <exec/lists.h>
#include <exec/nodes.h>
#include <dos/dos.h>
#include <dos/notify.h>
#include <intuition/intuition.h>
#include <intuition/classusr.h>

#define ZORRO_NAME     "Zorro"
#define ZORRO_VERSION  "1.85"
#define ZSTR2(x) #x
#define ZSTR(x) ZSTR2(x)
#define ZORRO_DATE     "1.1.2027"

#define ZPATH_MAX      512
#define ZNAME_MAX      108
#define ZHIST_MAX      32
#define ZPANES         2

/* ------------------------------------------------------------------ */
/* file kinds (also index the built-in icons through kind_icon())      */

enum {
    KIND_DIR, KIND_FILE, KIND_TEXT, KIND_IMAGE, KIND_AUDIO, KIND_VIDEO,
    KIND_ARCHIVE, KIND_DISKIMAGE, KIND_EXEC, KIND_SCRIPT, KIND_LIBRARY,
    KIND_FONT, KIND_DOCUMENT, KIND_INFO, KIND_LINKDIR, KIND_VOLUME,
    KIND_COUNT
};

/* ------------------------------------------------------------------ */
/* one directory entry; everything lives in the listing's memory pool */

#define ZEF_HASINFO   0x01      /* a matching .info exists */
#define ZEF_SNIFFED   0x02      /* kind refined from file contents */
#define ZEF_LINK      0x04
#define ZEF_HIDDEN    0x08      /* hidden by the current filter */
#define ZEF_ICONTRIED 0x10      /* icon view tried to load its .info */
#define ZEF_LONEICON  0x40      /* a .info with no file of its name: games often have that */
#define ZEF_THUMBTRIED 0x80     /* the small picture was asked for */

/* GADGETUP code of a pane gadget whose items start being dragged */
#define ZDRAG_CODE    0xFFFE
/* ... and of a press in a pane that did nothing else (empty space) */
#define ZACTIVE_CODE  0xFFFD
/* the list view (flist.c): rows selected by dragging up or down, a click on
 * a row, a double click, one with Shift or Ctrl, one on a column's title */
#define ZSWEEP_CODE   0xFFFC
#define ZCLICK_CODE   0xFFFB
#define ZDOUBLE_CODE  0xFFFA
#define ZTOGGLE_CODE  0xFFF9
#define ZTITLE_CODE   0xFFF8

typedef struct ZEntry {
    STRPTR name;
    STRPTR comment;             /* NULL if none */
    STRPTR sizetxt;             /* "12.3 KB" or "" for directories */
    STRPTR datetxt;             /* "2026-12-18 14:03" */
    ULONG  size;
    struct DateStamp date;
    LONG   dtype;               /* >0 directory, <0 file (ST_ values) */
    ULONG  prot;
    UBYTE  kind;
    UBYTE  flags;
    UBYTE  sel;                 /* selected (of its own: input.device writes it too) */
    UBYTE  shown;               /* it is one of the pane's rows */
    struct DiskObject *icon;    /* its .info, loaded by the icon view */
    STRPTR target;              /* full path, in virtual views (Devices, Desktop) */
    struct ZThumb *thumb;       /* an image's small picture, for the icon view */
} ZEntry;

typedef struct ZThumb { struct BitMap *bm; UWORD w, h; ULONG bytes; BOOL seen; } ZThumb;

/* a directory listing */
typedef struct ZListing {
    APTR     pool;
    ZEntry **ent;               /* all entries, sorted */
    ULONG    count, cap;
    ULONG    ndirs, nfiles;
    ULONG    totalsize;         /* of files, saturating */
    LONG     error;             /* IoErr() of the last read, 0 = ok */
} ZListing;

/* ------------------------------------------------------------------ */
/* panes                                                               */

enum { VIEW_LIST, VIEW_ICONS };
enum { SORT_NAME, SORT_SIZE, SORT_TYPE, SORT_DATE };

/* a list (flist.c): what it shows comes from its owner through op */
#define ZLCOLS 5
struct RastPort;
typedef struct ZLook { ULONG a, b; } ZLook;     /* what a row looks like: two equal ones look the same */
struct ZList;
struct ZListOps {
    const char *const *titles;  /* NULL: no titles, and one row can be selected */
    const UBYTE *right;         /* these columns are set to the right */
    LONG (*height)(struct ZList *l, LONG row);          /* NULL: all are l->rowh */
    BOOL (*selected)(struct ZList *l, LONG row);
    void (*select)(struct ZList *l, LONG a, LONG b, BOOL only);         /* a..b in any order; only: no others */
    void (*deselect)(struct ZList *l, LONG row);
    BOOL (*fixed)(struct ZList *l, LONG row);           /* cannot be selected; may be NULL */
    void (*look)(struct ZList *l, LONG row, ZLook *k);
    void (*cell)(struct ZList *l, struct RastPort *rp, LONG row, WORD col, WORD x, WORD y, WORD w, WORD h, BOOL sel);
};
typedef struct ZList {
    Object *o;                  /* its gadget */
    struct ZWinCtx *ctx;
    const struct ZListOps *op;
    void   *owner;
    LONG    n;                  /* rows */
    ULONG   ord;                /* counts the changes of the rows */
    WORD    rowh, minh;         /* a row's height; the smallest, if they differ */
    LONG    top, left;          /* first row, pixels to the right */
    WORD    ncols, sortcol;     /* sortcol: with the arrow, -1: none */
    BOOL    sortrev, titlechg, remeasure, stale;
    WORD    defw[ZLCOLS], ucw[ZLCOLS], cw[ZLCOLS];      /* columns: usual, set with the mouse (0: not), now */
    LONG    virt;               /* all of them */
    BOOL    hs;                 /* they do not fit: a scroller */
    WORD    fh, th, bx, by, bw, bh;     /* font, titles, the box of the rows */
    /* what is on the screen */
    ZLook  *look;
    LONG    maxlook, nlook, dtop, dleft, resty;
    /* the last click, written by the input.device task */
    volatile LONG  ev_row, ev_from;
    volatile ULONG ev_ord;
    volatile UWORD ev_code;     /* 0: already taken */
    ULONG   lsecs, lmics;
    LONG    lrow;
} ZList;

/* icon view state of a pane (grid.c) */
typedef struct ZGridState {
    LONG   top;                        /* first visible row */
    /* the last click, written by the input.device task */
    volatile LONG  click_idx;
    volatile UWORD click_qual;
    volatile BOOL  click_dbl;
    volatile BOOL  click_drag;         /* the press turned into a drag */
    volatile BOOL  wheeled;            /* scrolled by the wheel: scroller to update */
    WORD   px, py;                     /* where the press was */
    ULONG  lsecs, lmics;
    LONG   lidx;
} ZGridState;

struct ZWinCtx;

/* a tab of a pane that is not the one shown: where it is and how it looks.
 * The shown tab's state is the pane itself (tabs.c moves it in and out). */
#define ZTABS_MAX     12
typedef struct ZTab {
    char    *path;              /* AllocVec'd; NULL for the shown tab */
    int      view, sortby;
    BOOL     sortrev;
    char    *hist[ZHIST_MAX];
    int      hcount, hpos;
    struct ZRemote *rem;        /* kept open while the tab is hidden */
    struct ZArc *arc;
    char     label[32];
} ZTab;

typedef struct Pane {
    int      id;
    struct ZWinCtx *ctx;        /* the window the pane is in */
    ZGridState gst;
    char     path[ZPATH_MAX];   /* AmigaDOS path, e.g. "SYS:Prefs" */
    ZListing lst;
    ULONG    gen;               /* counts the listings shown: entries of an old one are gone */
    ZEntry **rows;              /* the entries shown, in order (both views) */
    LONG     nrows, rowcap;
    ZList    ls;                /* the list view */
    Object  *lb;                /* its gadget */
    Object  *grid;              /* icon gadget (icon view) */
    Object  *gscroll;           /* its scroller */
    Object  *header;            /* path label above the pane (split) */
    int      view;
    int      sortby;
    BOOL     sortrev;
    BOOL     showinfo;          /* show .info files */
    /* history */
    char    *hist[ZHIST_MAX];
    int      hcount, hpos;
    /* change notification */
    struct NotifyRequest nr;
    BOOL     notifying;
    BOOL     dirty;             /* change seen, refresh pending */
    struct DateStamp ddate;     /* directory date, for polling */
    ULONG    dirty_since;       /* ticks */
    ULONG    read_at, read_cost;    /* when it was read again last (ticks), and how long that took (ms) */
    /* lazy kind detection progress */
    ULONG    sniffpos;
    LONG     cursor, anchor;    /* keyboard cursor and shift-select anchor (row) */
    /* inside an archive: path is "<archive>/<inner>" for display */
    struct ZArc *arc;
    struct ZRemote *rem;        /* remote location (path is the URL) */
    int      virt;              /* VIRT_xxx: a virtual view, not a folder */
    char     inner[ZPATH_MAX];
    /* volume information for the status bar */
    char     voltxt[64];
    /* tabs (tabs.c): tab[curtab] is the one shown */
    ZTab     tab[ZTABS_MAX];
    int      ntabs, curtab;
    Object  *tabbar;            /* tabbar.c, only with 2+ tabs */
    Object  *tabgrp;            /* the layout it is in */
    /* filter (search.c): only names that match are shown */
    char     filter[64];
    char     fpat[132];         /* parsed pattern, when it has wildcards */
    BOOL     fwild;
    BOOL     fshow;             /* the filter bar is shown */
    BOOL     fclose;            /* left the folder: close the bar */
    Object  *fstr;              /* its string gadget */
    Object  *ftext;             /* and the words to find inside files */
    char     inside[64];        /* (kept while the gadgets are made again) */
    struct ZSearch *srch;       /* search:// view: the search running */
} Pane;

/* virtual views (virt.c) */
enum { VIRT_NONE, VIRT_DEVICES, VIRT_DESKTOP, VIRT_SEARCH };
#define VIRT_SEARCH_PREFIX "search://"     /* search://<folder>?<name> */
#define VIRT_DEVICES_PATH "devices://"
#define VIRT_DESKTOP_PATH "desktop://"
int  virt_kind(const char *path);
LONG virt_list(int kind, ZListing *l);
ZEntry *lst_new_entry(ZListing *l, const char *name, BOOL dir);
ZEntry *lst_new_found(ZListing *l, const char *name, BOOL dir);       /* a search result: a path is fine */
BOOL lst_finish_entry(ZListing *l, ZEntry *e);
void pane_entry_path(Pane *p, ZEntry *e, char *out, ULONG len);
void entry_icon_path(Pane *p, ZEntry *e, char *out, ULONG len);

/* split layout */
enum { SPLIT_NONE, SPLIT_VERT, SPLIT_HORIZ };

/* ------------------------------------------------------------------ */
/* globals (main.c / gui.c)                                            */

extern struct Screen *zscr;
extern struct DrawInfo *zdri;

/* screens with few, tall lines (640x256, 640x200): the small icons are
 * drawn 8 lines high, which there is as tall as they are wide */
#define ZCOMPACT_H  350
#define zcompact    (zscr && zscr->Height < ZCOMPACT_H)
#define ZICONH      (zcompact ? 8 : 16)

/* one file manager window. The functions work on the current one, zcur:
 * zwin, zpane and the rest below are its fields. */
typedef struct ZWinCtx {
    struct ZWinCtx *next;
    struct Window *win;         /* NULL while closed */
    Object  *winobj;
    Pane     pane[ZPANES];
    int      active;            /* index of the active pane */
    int      split;             /* SPLIT_xxx */
    Object  *places;            /* places.c */
    Object  *preview;           /* preview.c */
    BOOL     preview_on;
    void    *gui;               /* gui.c's state */
    void    *pl;                /* places.c's state */
    void    *pv;                /* preview.c's state */
    BOOL     closing;           /* close after its input */
} ZWinCtx;

extern ZWinCtx *zcur;           /* never NULL */
extern ZWinCtx *zwins;          /* all open windows */
#define zwin        (zcur->win)
#define zwinobj     (zcur->winobj)
#define zpane       (zcur->pane)
#define zactive     (zcur->active)
#define zsplit      (zcur->split)
#define zplaces     (zcur->places)
#define zpreview    (zcur->preview)
#define zpreview_on (zcur->preview_on)
#define FOR_WINDOWS(c) for (c = zwins; c; c = c->next)

/* prefs.c */
typedef struct ZPrefs {
    WORD x, y, w, h;            /* window box; w = 0: not saved yet */
    WORD sw, sh;                /* of the screen it is for; 0: not known */
    int  split;
    BOOL preview, showinfo;
    int  view[ZPANES], sort[ZPANES];
    BOOL rev[ZPANES];
    char path[ZPANES][ZPATH_MAX];
    BOOL nothumbs;              /* no small pictures of images in the icon view */
    BOOL session;               /* reopen the windows at start (session.c) */
    BOOL noclip;                /* ZorroClip does not start with Zorro */
    char theme[32];             /* icon theme, "" = Amiga icons */
    int  iconsize;              /* icon view: percent, 0 = 100 */
    LONG netlimit;              /* file operations over the network: KB a second at most, 0 = no limit */
} ZPrefs;
extern ZPrefs zprefs;
/* layout.c: the windows on screens of each size. Place 0: the settings, 1...: Session */
typedef struct { int x, y, w, h, split; BOOL preview; } ZLayout;
BOOL layout_get(int place, ZLayout *l);
void layout_put(int first, int last, const ZLayout *l, int n);
void layout_scale(ZLayout *l, int sw, int sh);
void layout_start(void);
void layout_save(void);
/* session.c: the windows open again at the next start */
void session_save(void);
void session_tick(void);        /* every 5 s */
void session_enable(BOOL on);
int  session_restore(void);     /* how many windows it opened */
extern BOOL gui_exact_box;      /* gui_new_window: no cascade */
BOOL zpicture_ok(const char *path);     /* preview.c: a DataTypes picture */
void prefs_load(void);
void prefs_save(void);
void gui_save_state(void);
extern struct MsgPort *znotifyport;
extern ULONG   zticks;          /* 100 ms ticks since start */
ULONG  zmillis(void);           /* a millisecond clock (timer.device) */
#define IDLE_MS 30              /* background work per tick */

/* debug log (build with -DZDEBUG): appends to Work:zorro.debug */
#ifdef ZDEBUG
void zdbg(const char *fmt, ...);
#define DBG(...) zdbg(__VA_ARGS__)
#else
#define DBG(...) ((void)0)
#endif

/* util.c */
void   fmt_size(char *buf, ULONG len, ULONG bytes);
void   fmt_date(char *buf, ULONG len, const struct DateStamp *ds);
int    natcmp(const char *a, const char *b);      /* natural, no case */
STRPTR pool_strdup(APTR pool, const char *s);
void   temp_path(const char *name, char *out, ULONG len);   /* pane.c: a copy in T:Zorro */
void   temp_reap(BOOL all);
BOOL   path_join(char *dst, ULONG len, const char *dir, const char *name);
BOOL   path_parent(char *path);                    /* FALSE at root */
const char *path_file(const char *path);
BOOL   is_module(const char *path);
BOOL   str_endsi(const char *s, const char *suffix);
LONG   xstrlcpy(char *d, const char *s, LONG n);
struct TagItem;
BOOL   wb_open(const char *path, struct TagItem *tags);           /* as a double click on its icon */
BPTR   cd_sys(void);
void   cd_back(BPTR old);
void   lone_icon(char *path);
BOOL   safe_write(const char *file, const char *data, LONG len);   /* never leaves half a file */
BOOL   plain_write(const char *file, const char *data, LONG len);   
BPTR   safe_read(const char *file);

/* dir.c */
void   listing_init(ZListing *l);
void   listing_free(ZListing *l);
LONG   listing_read(ZListing *l, const char *path);
void   listing_sort(ZListing *l, int by, BOOL rev);
const char *kind_name(int kind);
int    kind_from_name(const char *name, LONG dtype, ULONG prot);
BOOL   sniff_kind(ZEntry *e, const char *dirpath);

/* icons.c */
BOOL   icons_init(struct Screen *s);
void   icons_free(void);
void   icon_draw(struct RastPort *rp, int icon, WORD x, WORD y);
void   icon_draw_off(struct RastPort *rp, int icon, WORD x, WORD y);
void   icon_draw_scaled(struct RastPort *rp, int icon, WORD x, WORD y, int scale);
int    kind_icon(int kind);

/* theme.c */
extern char ztheme[32];
struct DiskObject;
struct DiskObject *theme_icon(const char *key);
struct DiskObject *theme_icon16(const char *key);
const char *theme_kind_key(int kind);
BOOL   theme_draw16(struct RastPort *rp, const char *key, WORD x, WORD y);
const char *zi_theme_key(int zi);
struct DiskObject *theme_for(int kind, struct DiskObject *own, const char *vol);
const char *theme_volume_key(const char *vol);
const char *theme_volume_known(const char *vol);  /* the same, for render hooks */
void   theme_set(const char *name);
void   theme_free(void);
int    theme_list(char names[][32], int max);
#define ZTHEMES 16              /* in the menu: CMD_THEME1..16 */
#define ZTHEMES_ALL 64          /* in the Manage window; more are not listed */
/* a .ztheme file: 0 = not one (err), 1 = new, 2 = installed already */
int    theme_peek(const char *file, char *name, char *err, ULONG errlen);
BOOL   theme_install(const char *file, char *err, ULONG errlen);
BOOL   gui_install_theme(const char *file);
void   gui_use_theme(const char *name);
void   gui_pick_theme(void);
void   gui_themes_changed(void);
BOOL   gui_remove_theme(const char *name, BOOL ask);
BOOL   theme_exists(const char *name);
BOOL   theme_remove(const char *name);
LONG   gui_mid_x(LONG w);            /* a window of ours goes in the middle of Zorro's */
LONG   gui_mid_y(LONG h);
void   themes_window(void);         /* themewin.c */
ULONG  palette_pick(struct Menu *menus);        /* palette.c: a CMD_, 0 = none */
void   gui_menus_tick(void);

/* grid.c (icon view) */
BOOL   grid_init(void);
void   grid_cleanup(void);
Object *grid_create(Pane *p, ULONG id);
void   grid_reload(Pane *p, BOOL totop);
BOOL   gui_have_window(void);
void   grid_redraw(Pane *p);
void   grid_show(Pane *p, LONG idx);
void   grid_scroll(Pane *p, LONG rows);
void   grid_scroll_to(Pane *p, LONG top);
LONG   grid_cols(Pane *p);
LONG   grid_page(Pane *p);
LONG   grid_last_click(Pane *p, UWORD *qual, BOOL *dbl);
LONG   grid_hit(Pane *p, WORD x, WORD y);   /* window coords -> index or -1 */
BOOL   grid_dragging(Pane *p);
BOOL   grid_zoom(int dir);      /* 1 larger, -1 smaller, 0 normal; TRUE if it changed */
int    grid_zoom_wanted(void);  /* Ctrl+wheel turned over the icons: steps, once */
BOOL   grid_idle(Pane *p);
BOOL   grid_pending(Pane *p);
void   grid_redraw_entry(Pane *p, ZEntry *e);
void   pane_grid_click(Pane *p);

/* deps.c: software some features need */
enum { DEP_TCPIP, DEP_AMISSL, DEP_XAD, DEP_DACONTROL, DEP_LHA, DEP_ZIP, DEP_BROWSER, DEP_COUNT };
BOOL   deps_have(int d);
BOOL   deps_need(int d);        /* FALSE: missing, and the user was told */
void   deps_missing(int d);
void   deps_report(void);
void   tools_start(void);      /* those that start with Zorro */
void   tool_run(const char *prog, const char *args);  /* ZorroNet, ZorroUpdate */
void   web_run(void);                /* the web browser, through C:zweb */
void   prog_run(const char *name);    /* AmiPart, iGame: those of others that the installer and ZorroUpdate can put in */
BOOL   tool_missing(ULONG cmd);      /* the program of this item of the Tools menu is not here */
BOOL   tools_changed(void);          /* since the last look one came or went */
void   gui_tools_changed(void);
void   desktop_menus_stale(void);
void   update_check(void);     /* the weekly one */
void   clip_keys(BOOL on);      /* ZorroClip starts, or ends */

/* dnd.c */
void   dnd_cleanup(void);
Object *dnd_pointer(void);

BOOL   lb_need(void);          /* gui.c: listbrowser.gadget, for the windows that have one */

/* flist.c: lists */
BOOL   zl_init(void);
void   zl_cleanup(void);
Object *zl_create(ZList *l, ULONG id);
void   zl_free(ZList *l);
void   zl_lock(void);           /* the rows of any list are changed: no waiting meanwhile */
void   zl_unlock(void);
void   zl_rows(ZList *l, LONG n, WORD rowh);            /* inside of it: how many, how high */
void   zl_more(ZList *l, LONG n, WORD rowh);            /* the same rows, and new ones below them */
BOOL   zl_event(ZList *l, UWORD code, LONG *row, LONG *from);   /* what the mouse did, for the message with this code */
void   zl_sync(ZList *l, BOOL all);                     /* draws what looks different now */
void   zl_show(ZList *l, LONG i);
void   zl_scroll(ZList *l, LONG rows, LONG side);
LONG   zl_page(ZList *l);
LONG   zl_hit(ZList *l, WORD x, WORD y);                /* -1: none, -2: below the last row */
void   zl_text(struct RastPort *rp, const char *s, WORD x, WORD y, WORD w, BOOL right);
Object *name_image(void);
void   name_image_set(Object *o, const char *text, WORD width, WORD pen, BOOL bold);   /* BOOPSI image for buttons */

/* pane.c */
void   pane_init(Pane *p, int id);
void   pane_free(Pane *p);
BOOL   pane_go(Pane *p, const char *path, BOOL addhist);
BOOL   pane_preload(Pane *p, const char *path);
extern BOOL zreload;
void   pane_refresh(Pane *p, BOOL keepsel);
void   pane_back(Pane *p);
void   pane_forward(Pane *p);
void   pane_parent(Pane *p);
void   pane_open_selected(Pane *p);
void   pane_open_wb(Pane *p);
void   pane_remote_path(Pane *p, const char *name, char *out, ULONG len);
void   pane_list_init(Pane *p);
LONG   pane_hit(Pane *p, WORD x, WORD y);               /* the row at a window position, or -1 */
ZEntry *pane_row(Pane *p, LONG idx);
void   pane_sync(Pane *p);      /* the selection changed */
void   pane_warm(Pane *p);      /* the theme's icons, before they are drawn */
void   pane_select_all(Pane *p, BOOL on);
void   pane_select_only(Pane *p, LONG idx);   /* just this row */
ZEntry *pane_cursor(Pane *p);
void   pane_move_cursor(Pane *p, LONG delta, BOOL extend);
void   pane_status(Pane *p, char *buf, ULONG len);
void   pane_notify_start(Pane *p);
void   pane_notify_stop(Pane *p);
void   pane_idle(Pane *p);
void   pane_set_sort(Pane *p, int by);
void   pane_typeahead(Pane *p, const char *prefix);
ULONG  pane_selected_count(Pane *p);
BOOL   pane_row_selected(Pane *p, LONG idx);

void   pane_poll(Pane *p);

/* search.c: the filter of a pane and searching subfolders */
BOOL   filter_match(Pane *p, const char *name);
void   filter_compile(Pane *p);
BOOL   search_parse(const char *path, char *root, ULONG rlen, char *pat, ULONG plen);
void   search_text(const char *path, char *text, ULONG len);   /* to find inside files */
void   search_url(char *out, ULONG len, const char *root, const char *pat, const char *text);
BOOL   search_start(Pane *p, const char *root, const char *pat, const char *text);
BOOL   search_foreign(Pane *p);             /* results on a server or in an archive */
BOOL   search_step(Pane *p, ULONG ms);      /* TRUE while it goes on */
void   search_stop(Pane *p);                /* stop scanning, keep results */
void   search_free(Pane *p);
BOOL   search_running(Pane *p);
BOOL   search_hungry(Pane *p);
void   search_status(Pane *p, ULONG shown, char *buf, ULONG len);
void   pane_set_filter(Pane *p, const char *f);
void   pane_add_nodes(Pane *p, ULONG from);  /* entries from..count got added */
BOOL   pane_reveal(Pane *p, const char *full);  /* its folder, with it selected */
void   gui_filter_tick(void);

/* openwith.c: Open With, and your own menu items (ENVARC:Zorro/OpenWith) */
#define OPENWITH_MAX 32
int    openwith_items(Pane *p, BOOL here, const char **labels, int max);
BOOL   openwith_run(Pane *p, int i, BOOL here);   /* i: as openwith_items listed */
BOOL   openwith_pick(Pane *p);                    /* Open With...: a program */
void   openwith_edit(void);
const char *openwith_menu(int i, int *rule);      /* the Commands menu's items */
BOOL   openwith_changed(void);
BOOL   openwith_menu_run(Pane *p, int rule);
void   openwith_free(void);
void   text_edit(const char *file);                 /* in the editor the system has */

/* programs.c: the Programs menu of the desktop */
#define PROGRAMS_MAX 240
struct NewMenu;
BOOL   programs_changed(void);
LONG   programs_load(void);
LONG   programs_menu(struct NewMenu *nm, ULONG base);
void   programs_run(LONG i);
void   programs_edit(void);
void   programs_free(void);
ULONG  pane_selected_entries(Pane *p, ZEntry **v, ULONG max);

/* tabs.c */
void   tabs_init(Pane *p);
void   tabs_free(Pane *p);
BOOL   tab_new(Pane *p, const char *path, BOOL show);   /* after the current one */
BOOL   tab_select(Pane *p, int k);
void   tab_close(Pane *p, int k);
void   tab_cycle(Pane *p, int d);
void   tab_label(const char *path, char *out, ULONG len);
BOOL   tabs_labels(Pane *p);    /* TRUE if a label changed */
void   tab_move(Pane *p, int k, int to);
void   tab_path(Pane *p, int k, char *out, ULONG len);   /* "": no place for files */
void   gui_tabs_changed(Pane *p, BOOL relayout);

/* tabbar.c: the gadget */
enum { TBE_NONE, TBE_SELECT, TBE_CLOSE, TBE_MOVE };
/* thumbs.c: small pictures of images */
void   thumb_free(ZThumb *t);
ULONG  thumbs_sigmask(void);
BOOL   thumbs_idle(void);
BOOL   thumbs_room(ULONG *max);        /* FALSE: no memory for another; max: for all of them together */
BOOL   thumbs_want(Pane *p, ZEntry *e, UWORD tw, UWORD th, BOOL flat);
void   thumbs_done(void);
void   thumbs_cleanup(void);
void   grid_thumb(Pane *p, ZEntry *e, ZThumb *t, UWORD tw);     /* here it is (NULL: there is none) */
BOOL   grid_thumbs_pending(Pane *p);
void   grid_thumbs_drop(Pane *p);
typedef struct ZTool { ULONG id; int icon; } ZTool;     /* a list of them ends with id 0 */
Object *toolbar_create(const ZTool *but, ULONG gid);
void   toolbar_cleanup(void);
ULONG  toolbar_event(Object *o);
void   toolbar_disable(Object *o, struct Window *w, ULONG id, BOOL off);
Object *tabbar_create(Pane *p, ULONG id);
void   tabbar_cleanup(void);
void   tabbar_redraw(Pane *p);
int    tabbar_event(Pane *p, int *a, int *b);
int    tabbar_hit(Pane *p, WORD x, WORD y);
void   tabbar_target(Pane *p, int k);

/* places.c */
Object *places_create(void);
void   places_refresh(void);
BOOL   places_path(LONG index, char *buf, ULONG len);
void   places_free(void);
ULONG  places_volhash(void);
enum { PLK_NONE, PLK_HEADER, PLK_BMHEADER, PLK_STANDARD, PLK_VOLUME, PLK_BOOKMARK };
LONG   places_hit(ZWinCtx *c, WORD x, WORD y);
LONG   places_event(void);     /* the row clicked, or -1 */
void   places_sync(void);
int    places_kind(ZWinCtx *c, LONG index, char *path, ULONG len, char *label, ULONG llen);
int    places_bookmark_add(const char *path);
BOOL   places_bookmark_remove(const char *path);
BOOL   places_bookmark_move(const char *path, int d);
LONG   places_bookmark_pos(const char *path, LONG *count);
void   places_highlight(LONG index);

/* preview.c */
Object *preview_create(void);
void   preview_free(void);
void   preview_tick(void);
void   preview_resized(void);
void   preview_invalidate(void);

/* gui.c */
BOOL   gui_open(BOOL show);
void   gui_show(const char *path);
BOOL   gui_new_window(const char *path, BOOL split);
void   gui_close_window(ZWinCtx *c);
BOOL   gui_input(ULONG sig);                     /* FALSE = quit */
BOOL   gui_reap(void);
void   gui_close(void);
void   gui_update_location(void);
void   gui_update_status(void);
void   gui_set_active(int pane);
BOOL   gui_drop_target(struct Window *w, WORD sx, WORD sy, char *dest, ULONG len, Pane **tp);
void   gui_set_split(int mode);
BOOL   gui_handle(ULONG result, UWORD code);    /* FALSE = quit */
BOOL   gui_rawkey(UWORD code, UWORD qual);       /* FALSE = quit */
extern BOOL zrexx_quiet;
extern char zlasterr[256];
void   gui_message(const char *title, const char *text);
/* waiting for an answer: a click on another window of Zorro brings the question back to the front */
ULONG  gui_wait(ULONG sig, struct Window *front);
void   gui_raise(struct Window *front);
void   gui_wait_done(void);
LONG   gui_easy(struct Window *ref, struct EasyStruct *es, ULONG *idcmp, ...);     /* idcmp: NULL */
void   gui_busy(BOOL on);
void   gui_flash(const char *msg);          /* short message in the status bar */
void   gui_flash_tick(void);                /* timer: restore the status */
BOOL   gui_ask(const char *title, const char *prompt, char *buf, ULONG len);
BOOL   gui_ask_name(const char *title, const char *prompt, char *buf, ULONG len);     /* a file's: UTF-8 */
BOOL   gui_ask_secret(const char *title, const char *prompt, char *buf, ULONG len);
void   gui_job_progress(void);
ULONG  gui_sigmask(void);

/* strfield.c */
struct IClass;
struct IClass *sf_class(void);              /* the text fields' */
struct IClass *nf_class(void);              /* the number fields' */
void   sf_cleanup(void);
void   gui_pasted(void);                    /* gui.c */
BOOL   text_to_clipboard(const char *s, LONG n);
void   copy_path_text(const char *path);
void   copy_names(Pane *p, BOOL paths);     /* of what is selected, as text for other programs */

/* arexx.c */
BOOL   arexx_init(void);
void   arexx_free(void);
ULONG  arexx_sigmask(void);
void   arexx_handle(void);
extern BOOL zquit_request;

struct Menu;
struct Window;
void menus_init(struct Menu *m);
BOOL menus_picked(struct Window *w);

#endif
