/*
 * ZorroTheme - turns a Linux icon theme into a Zorro icon theme, on the
 * Amiga: a .tar.gz, .tar.xz, .tar.bz2, .tar or .zip from store.kde.org,
 * gnome-look.org or GitHub, or an unpacked theme folder.
 *
 *   ZorroTheme FROM/A,TO/K,SIZE/N/K,INSTALL/S
 *
 * INSTALL gives the result to a running Zorro (ARexx INSTALLTHEME), as
 * View > Icon Theme > Install... does with an archive; else the .ztheme
 * files are written to TO (by default next to FROM). Started from its
 * icon it asks for the file.
 *
 * The same as tools/mkztheme.py + mktheme.py: the icons Zorro uses are
 * looked up as the freedesktop icon theme rules say (sizes, scalable,
 * inherited themes), drawn at 48x48 and 16x16 and made 255 colours.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <workbench/startup.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/fuelgauge.h>
#include <gadgets/listbrowser.h>
#include <images/label.h>
#include <libraries/asl.h>
#include <rexx/storage.h>
#include <rexx/errors.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/fuelgauge.h>
#include <proto/listbrowser.h>
#include <proto/label.h>
#include <proto/asl.h>
#include <proto/timer.h>
#include <proto/rexxsyslib.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "zt.h"

static const char ver[] __attribute__((used)) = "$VER: ZorroTheme 1.4 (25.12.2026)";

/* ReAction and the decoders need more than the 4 KB of a plain Run */
extern void __stkinit(void);
void *__stkinit_ref = __stkinit;
unsigned long __stack = 65536;

struct RxsLib *RexxSysBase;

/* ------------------------------------------------------------------ */
/* the icons Zorro uses (as tools/mktheme.py)                          */

#define WBDISK 1
#define WBDRAWER 2
#define WBTOOL 3
#define WBPROJECT 4
#define WBGARBAGE 5

typedef struct { const char *key; int type; const char *names[5]; } Icon;

static const Icon icons[] = {
    { "folder", WBDRAWER, { "folder", "inode-directory" } },
    { "folder-remote", WBDRAWER, { "folder-remote", "network-server", "folder" } },
    { "user-home", WBDRAWER, { "user-home", "folder-home", "folder" } },
    { "user-desktop", WBDRAWER, { "user-desktop", "desktop", "folder" } },
    { "user-trash", WBGARBAGE, { "user-trash", "user-trash-full", "trashcan_empty" } },
    { "user-trash-full", WBGARBAGE, { "user-trash-full", "user-trash" } },
    { "computer", WBDISK, { "computer", "system", "drive-harddisk" } },
    { "drive-harddisk", WBDISK, { "drive-harddisk", "harddrive", "drive-harddisk-system" } },
    { "drive-removable-media", WBDISK, { "drive-removable-media", "drive-removable-media-usb", "media-removable", "drive-harddisk" } },
    { "media-floppy", WBDISK, { "media-floppy", "drive-removable-media", "drive-harddisk" } },
    { "drive-optical", WBDISK, { "drive-optical", "media-optical", "drive-harddisk" } },
    { "media-memory", WBDISK, { "media-memory", "drive-harddisk-solidstate", "drive-harddisk" } },
    { "network-workgroup", WBDISK, { "network-workgroup", "network-server", "folder-remote" } },
    { "text-x-generic", WBPROJECT, { "text-x-generic", "text-plain", "text-x-preview" } },
    { "unknown", WBPROJECT, { "unknown", "application-octet-stream", "text-x-generic" } },
    { "image-x-generic", WBPROJECT, { "image-x-generic", "image-png", "image" } },
    { "audio-x-generic", WBPROJECT, { "audio-x-generic", "audio-mpeg", "audio" } },
    { "video-x-generic", WBPROJECT, { "video-x-generic", "video-mp4", "video" } },
    { "package-x-generic", WBPROJECT, { "package-x-generic", "application-x-archive", "application-zip" } },
    { "application-x-cd-image", WBPROJECT, { "application-x-cd-image", "application-x-raw-disk-image", "media-optical", "package-x-generic" } },
    { "application-x-executable", WBTOOL, { "application-x-executable", "application-x-executable-script", "system-run", "exec" } },
    { "text-x-script", WBPROJECT, { "text-x-script", "application-x-shellscript", "text-x-generic" } },
    { "application-x-sharedlib", WBPROJECT, { "application-x-sharedlib", "application-x-object", "unknown" } },
    { "font-x-generic", WBPROJECT, { "font-x-generic", "application-x-font-ttf", "font" } },
    { "x-office-document", WBPROJECT, { "x-office-document", "application-pdf", "text-x-generic" } },
    { "application-pdf", WBPROJECT, { "application-pdf", "x-office-document" } },
    { "text-html", WBPROJECT, { "text-html", "text-x-generic" } },
};
#define NICONS (int)(sizeof(icons) / sizeof(icons[0]))

static const UBYTE matte[3] = { 170, 170, 170 };

/* a file named like one of the icons, not a one-colour panel one */
BOOL zt_wanted(const char *path)
{
    const char *b = strrchr(path, '/'), *dot;
    char stem[64];
    int i, k;
    b = b ? b + 1 : path;
    dot = strrchr(b, '.');
    if (!dot || (strcmp(dot, ".png") && strcmp(dot, ".svg")) || dot - b >= (int)sizeof(stem))
        return FALSE;
    memcpy(stem, b, dot - b);
    stem[dot - b] = 0;
    {
        /* "symbolic" in the folder part */
        char d[512];
        int n = b - path;
        if (n >= (int)sizeof(d))
            n = sizeof(d) - 1;
        memcpy(d, path, n);
        d[n] = 0;
        if (strstr(d, "symbolic"))
            return FALSE;
    }
    for (i = 0; i < NICONS; i++)
        for (k = 0; k < 5 && icons[i].names[k]; k++)
            if (!strcmp(stem, icons[i].names[k]))
                return TRUE;
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* the themes found                                                    */

typedef struct { char *name; int size, scale; BOOL scalable; } Dir;

typedef struct Theme {
    char root[512];             /* its folder in the archive ("" = the top) */
    char name[32];
    char *inherits;
    Dir *dirs;
    int ndirs;
    int chain[8], nchain;       /* itself and what it inherits, as indexes */
    BOOL build;
} Theme;

#define MAXTHEMES 64
static Theme themes[MAXTHEMES];
static int nthemes;
static char fromname[108];      /* the archive's name, without its ending */

static char *trimdup(const char *s, int n)
{
    char *o;
    while (n && (*s == ' ' || *s == '\t'))
        s++, n--;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        n--;
    if (!(o = malloc(n + 1)))
        return NULL;
    memcpy(o, s, n);
    o[n] = 0;
    return o;
}

/* key in section sec of an index.theme: a new string or NULL */
static char *ini_get(const char *txt, const char *sec, const char *key)
{
    const char *p = txt;
    BOOL in = FALSE;
    int kl = strlen(key), sl = strlen(sec);
    while (*p) {
        const char *e = strchr(p, '\n');
        int n = e ? e - p : (int)strlen(p);
        while (n && (*p == ' ' || *p == '\t'))
            p++, n--;
        if (n && *p == '[')
            in = n >= sl + 2 && !strncmp(p + 1, sec, sl) && p[sl + 1] == ']';
        else if (in && n > kl && !strncmp(p, key, kl)) {
            const char *q = p + kl;
            while (q < p + n && (*q == ' ' || *q == '\t'))
                q++;
            if (q < p + n && *q == '=')
                return trimdup(q + 1, p + n - q - 1);
        }
        if (!e)
            break;
        p = e + 1;
    }
    return NULL;
}

static void add_dirs(Theme *t, const char *txt, const char *list)
{
    const char *p = list;
    while (p && *p) {
        const char *c = strchr(p, ',');
        int n = c ? c - p : (int)strlen(p);
        char *d = trimdup(p, n);
        if (d && *d) {
            Dir *nd = realloc(t->dirs, (t->ndirs + 1) * sizeof(Dir));
            char *v;
            if (!nd) {
                free(d);
                return;
            }
            t->dirs = nd;
            nd = &t->dirs[t->ndirs++];
            nd->name = d;
            nd->size = (v = ini_get(txt, d, "Size")) ? atoi(v) : 48;
            free(v);
            nd->scale = (v = ini_get(txt, d, "Scale")) ? atoi(v) : 1;
            free(v);
            if (nd->scale < 1)
                nd->scale = 1;
            nd->scalable = (v = ini_get(txt, d, "Type")) && !strcmp(v, "Scalable");
            free(v);
        } else
            free(d);
        p = c ? c + 1 : NULL;
    }
}

static const char *basename_of(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static void find_themes(void)
{
    Ent *e;
    nthemes = 0;
    for (e = ent_first(); e && nthemes < MAXTHEMES; e = e->all) {
        Theme *t;
        char *dl, *sdl;
        int n;
        if (strcmp(basename_of(e->path), "index.theme") || !e->data)
            continue;
        dl = ini_get((char *)e->data, "Icon Theme", "Directories");
        sdl = ini_get((char *)e->data, "Icon Theme", "ScaledDirectories");
        if (!dl) {
            /* no Directories at all: not a theme (an empty list is one:
             * it takes all from the ones it inherits) */
            free(sdl);
            continue;
        }
        t = &themes[nthemes];
        memset(t, 0, sizeof(*t));
        n = basename_of(e->path) - e->path;
        if (n)
            n--;                        /* without the / */
        if (n >= (int)sizeof(t->root))
            continue;
        memcpy(t->root, e->path, n);
        t->root[n] = 0;
        add_dirs(t, (char *)e->data, dl);
        add_dirs(t, (char *)e->data, sdl);
        free(dl);
        free(sdl);
        t->inherits = ini_get((char *)e->data, "Icon Theme", "Inherits");
        {
            /* the name: its folder, or the archive's for one at the top */
            const char *b = t->root[0] ? basename_of(t->root) : fromname;
            int i = 0;
            for (; *b && i < 29; b++)
                if (!strchr("/:\"*?#", *b) && (UBYTE)*b >= 32 && (UBYTE)*b < 127)
                    t->name[i++] = *b;
            t->name[i] = 0;
            while (i && t->name[i - 1] == ' ')
                t->name[--i] = 0;
        }
        nthemes++;
    }
    /* sorted by name */
    {
        int i, j;
        for (i = 1; i < nthemes; i++)
            for (j = i; j > 0 && strcasecmp(themes[j - 1].name, themes[j].name) > 0; j--) {
                Theme x = themes[j];
                themes[j] = themes[j - 1];
                themes[j - 1] = x;
            }
    }
}

static int theme_by_dirname(const char *n)
{
    int i;
    for (i = 0; i < nthemes; i++)
        if (!strcmp(basename_of(themes[i].root), n) && themes[i].root[0])
            return i;
    return -1;
}

/* the theme and the ones it inherits from (found in the archive too),
 * then hicolor */
static void make_chain(int ti)
{
    Theme *t = &themes[ti];
    int todo[16], nt = 0, i, h;
    t->nchain = 0;
    todo[nt++] = ti;
    while (nt && t->nchain < 7) {
        int k = todo[0], j;
        memmove(todo, todo + 1, --nt * sizeof(int));
        for (j = 0; j < t->nchain && t->chain[j] != k; j++)
            ;
        if (j < t->nchain)
            continue;
        t->chain[t->nchain++] = k;
        if (themes[k].inherits) {
            const char *p = themes[k].inherits;
            while (*p && nt < 16) {
                const char *c = strchr(p, ',');
                int n = c ? c - p : (int)strlen(p);
                char *nm = trimdup(p, n);
                int f = nm ? theme_by_dirname(nm) : -1;
                free(nm);
                if (f >= 0)
                    todo[nt++] = f;
                if (!c)
                    break;
                p = c + 1;
            }
        }
    }
    h = theme_by_dirname("hicolor");
    if (h >= 0 && t->nchain < 8) {
        for (i = 0; i < t->nchain && t->chain[i] != h; i++)
            ;
        if (i == t->nchain)
            t->chain[t->nchain++] = h;
    }
}

/* the best file for name at size in one theme (as mktheme.Theme.find) */
static BOOL find_in(Theme *t, const char *name, int want, char *out)
{
    int best = -1, d;
    static char p[700];
    for (d = 0; d < t->ndirs; d++) {
        Dir *dr = &t->dirs[d];
        int x;
        if (strstr(dr->name, "symbolic"))
            continue;
        for (x = 0; x < 2; x++) {
            int eff = dr->size * dr->scale, score;
            Ent *e;
            snprintf(p, sizeof(p), "%s%s%s/%s%s", t->root, t->root[0] ? "/" : "", dr->name, name, x ? ".svg" : ".png");
            if (!(e = ent_find(p)) || !e->seen)
                continue;
            if (dr->scalable)
                score = 100;
            else if (eff == want)
                score = 0;
            else if (eff > want)
                score = 200 + (eff - want);
            else
                score = 1000 + (want - eff) * 100;
            if (dr->scale > 1)
                score += 50;
            if (best < 0 || score < best) {
                best = score;
                strcpy(out, p);
            }
        }
    }
    return best >= 0;
}

static BOOL find_icon(Theme *t, const char *name, int want, char *out)
{
    int i;
    for (i = 0; i < t->nchain; i++)
        if (find_in(&themes[t->chain[i]], name, want, out))
            return TRUE;
    return FALSE;
}

/* the file for an icon key; FALSE if the theme has none */
static BOOL pick(Theme *t, const Icon *ic, int size, char *out)
{
    int k;
    for (k = 0; k < 5 && ic->names[k]; k++)
        if (find_icon(t, ic->names[k], size, out))
            return TRUE;
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

enum { G_TEXT = 1, G_GAUGE, G_DETAIL, G_STOP, G_LIST, G_GO, G_CANCEL };
static Object *win, *gad[G_CANCEL + 1];
static struct Window *w;
static struct Screen *scr;
static BOOL stopped;
char zt_passname[64] = "Reading";
static char textbuf[200], detailbuf[200];
static ULONG lastlevel = ~0UL;
static struct timeval lastdraw;
struct Device *TimerBase;
static struct timerequest treq;

static void set(int g, ULONG tag, ULONG val)
{
    if (w && gad[g])
        if (SetGadgetAttrs((struct Gadget *)gad[g], w, NULL, tag, val, TAG_DONE))
            RefreshGList((struct Gadget *)gad[g], w, NULL, 1);
}

BOOL zt_poll(void)
{
    ULONG m;
    UWORD code;
    if (!win || !w)
        return !stopped;
    while ((m = RA_HandleInput(win, &code)) != WMHI_LASTMSG)
        switch (m & WMHI_CLASSMASK) {
        case WMHI_CLOSEWINDOW:
            stopped = TRUE;
            break;
        case WMHI_GADGETUP:
            if ((m & WMHI_GADGETMASK) == G_STOP)
                stopped = TRUE;
            break;
        case WMHI_RAWKEY:
            if (code == 0x45)
                stopped = TRUE;
            break;
        }
    if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
        stopped = TRUE;
    return !stopped;
}

void zt_status(const char *text)
{
    strncpy(textbuf, text, sizeof(textbuf) - 1);
    set(G_TEXT, GA_Text, (ULONG)textbuf);
}

static void detail(const char *text)
{
    strncpy(detailbuf, text, sizeof(detailbuf) - 1);
    set(G_DETAIL, GA_Text, (ULONG)detailbuf);
}

/* the gauge, at most 10 times a second */
void zt_progress(ULONG done, ULONG total)
{
    ULONG level = total ? (ULONG)((double)done * 1000 / total) : 0;
    struct timeval now;
    if (level > 1000)
        level = 1000;
    if (level == lastlevel)
        return;
    if (TimerBase) {
        GetSysTime(&now);
        if (level != 1000 && level != 0 && now.tv_secs == lastdraw.tv_secs &&
            now.tv_micro - lastdraw.tv_micro < 100000)
            return;
        lastdraw = now;
    }
    lastlevel = level;
    set(G_GAUGE, FUELGAUGE_Level, level);
}

static BOOL open_window(const char *title)
{
    if (!(scr = LockPubScreen(NULL)))
        return FALSE;
    win = WindowObject,
        WA_Title, (ULONG)title,
        WA_PubScreen, (ULONG)scr,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
        WA_Activate, TRUE,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_AddChild, gad[G_TEXT] = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE, GA_Text, (ULONG)textbuf,
            End,
            LAYOUT_AddChild, gad[G_GAUGE] = FuelGaugeObject,
                FUELGAUGE_Min, 0, FUELGAUGE_Max, 1000, FUELGAUGE_Level, 0,
                FUELGAUGE_Percent, TRUE, FUELGAUGE_Ticks, 0,
            End,
            CHILD_MinWidth, 400,
            CHILD_MinHeight, scr->Font->ta_YSize + 8,
            LAYOUT_AddChild, gad[G_DETAIL] = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE, GA_Text, (ULONG)detailbuf,
            End,
            LAYOUT_AddChild, HLayoutObject, LAYOUT_HorizAlignment, LALIGN_CENTER,
                LAYOUT_AddChild, gad[G_STOP] = ButtonObject, GA_ID, G_STOP, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"   _Stop   ", End,
                CHILD_WeightedWidth, 0,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!win || !(w = RA_OpenWindow(win))) {
        if (win)
            DisposeObject(win);
        win = NULL;
        UnlockPubScreen(NULL, scr);
        return FALSE;
    }
    return TRUE;
}

static void close_window(void)
{
    if (win)
        DisposeObject(win);
    win = NULL;
    w = NULL;
    if (scr)
        UnlockPubScreen(NULL, scr);
    scr = NULL;
}

static BOOL shell;              /* started from the Shell, not for Zorro */

static void message(const char *text)
{
    if (shell) {
        /* one line for each line of the text */
        PutStr((STRPTR)"ZorroTheme: ");
        PutStr((STRPTR)text);
        PutStr((STRPTR)"\n");
        return;
    }
    {
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"ZorroTheme", (STRPTR)"%s", (STRPTR)"OK" };
    EasyRequest(w, &es, NULL, (ULONG)text);
    }
}

/* several themes in one archive: which ones? FALSE = none */
static BOOL choose(void)
{
    struct List l;
    struct Node *n;
    Object *cw;
    struct Window *cwin;
    Object *lb;
    BOOL done = FALSE, ok = FALSE;
    ULONG sig;
    int i;
    NewList(&l);
    for (i = 0; i < nthemes; i++)
        if (themes[i].build && (n = AllocListBrowserNode(1, LBNA_CheckBox, TRUE, LBNA_Checked, TRUE,
                                                          LBNA_Column, 0, LBNCA_Text, (ULONG)themes[i].name, TAG_DONE)))
            AddTail(&l, n);
    cw = WindowObject,
        WA_Title, (ULONG)"ZorroTheme - Which themes?",
        WA_PubScreen, (ULONG)scr,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_AddImage, LabelObject, LABEL_Text, (ULONG)"The archive has these icon themes. Convert:", End,
            LAYOUT_AddChild, lb = ListBrowserObject, GA_ID, G_LIST, GA_RelVerify, TRUE,
                LISTBROWSER_Labels, (ULONG)&l, LISTBROWSER_ShowSelected, FALSE,
            End,
            CHILD_MinHeight, scr->Font->ta_YSize * 10,
            CHILD_MinWidth, 300,
            LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_GO, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Convert", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_CANCEL, GA_RelVerify, TRUE, GA_Text, (ULONG)"Cancel", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!cw || !(cwin = RA_OpenWindow(cw))) {
        if (cw)
            DisposeObject(cw);
        FreeListBrowserList(&l);
        return TRUE;                    /* all of them */
    }
    GetAttr(WINDOW_SigMask, cw, &sig);
    while (!done) {
        ULONG m;
        UWORD code;
        Wait(sig | SIGBREAKF_CTRL_C);
        while ((m = RA_HandleInput(cw, &code)) != WMHI_LASTMSG)
            switch (m & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW: done = TRUE; break;
            case WMHI_RAWKEY: if (code == 0x45) done = TRUE; break;
            case WMHI_GADGETUP:
                if ((m & WMHI_GADGETMASK) == G_GO)
                    ok = done = TRUE;
                else if ((m & WMHI_GADGETMASK) == G_CANCEL)
                    done = TRUE;
                break;
            }
    }
    if (ok) {
        /* the checked ones stay */
        i = 0;
        for (n = l.lh_Head; n->ln_Succ; n = n->ln_Succ) {
            ULONG c = 0;
            while (i < nthemes && !themes[i].build)
                i++;
            GetListBrowserNodeAttrs(n, LBNA_Checked, (ULONG)&c, TAG_DONE);
            if (i < nthemes)
                themes[i++].build = c != 0;
        }
        ok = FALSE;
        for (i = 0; i < nthemes; i++)
            if (themes[i].build)
                ok = TRUE;
    }
    DisposeObject(cw);
    FreeListBrowserList(&l);
    (void)lb;
    return ok;
}

/* ------------------------------------------------------------------ */
/* the work                                                            */

/* one icon at size as RGBA; NULL if it cannot be read */
static UBYTE *load(const char *path, int size)
{
    ULONG len;
    const UBYTE *d = ent_data(path, &len);
    int wd, ht;
    UBYTE *im;
    if (!d)
        return NULL;
    if (len > 4 && !memcmp(d, "\x89PNG", 4)) {
        if (!(im = png_decode(d, len, &wd, &ht)))
            return NULL;
        return fit(im, wd, ht, size);
    }
    return svg_render(d, len, size);
}

/* the licence of a theme: a LICENSE/COPYING file in its folder or the
 * two above it (the first by name in the nearest) */
static const char *licence_of(Theme *t)
{
    char dir[512];
    int up;
    strcpy(dir, t->root);
    for (up = 0; up < 3; up++) {
        Ent *e, *best = NULL;
        int dl = strlen(dir);
        for (e = ent_first(); e; e = e->all) {
            const char *b = basename_of(e->path);
            int pl = b - e->path;
            if (!e->data || (pl ? pl - 1 : 0) != dl || (dl && strncmp(e->path, dir, dl)))
                continue;
            if (strncasecmp(b, "LICENSE", 7) && strncasecmp(b, "LICENCE", 7) && strncasecmp(b, "COPYING", 7))
                continue;
            if (!best || strcmp(b, basename_of(best->path)) < 0)
                best = e;
        }
        if (best)
            return (char *)best->data;
        if (!dl)
            break;
        {
            char *s = strrchr(dir, '/');
            if (s)
                *s = 0;
            else
                dir[0] = 0;
        }
    }
    return NULL;
}

/* UTF-8 to Latin-1, other characters as ? */
static ULONG latin1(const char *s, char *out, ULONG max)
{
    ULONG o = 0;
    const UBYTE *p = (const UBYTE *)s;
    while (*p && o < max) {
        ULONG c = *p++;
        if (c >= 0x80) {
            int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
            c &= more == 3 ? 7 : more == 2 ? 15 : 31;
            while (more-- && (*p & 0xc0) == 0x80)
                c = c << 6 | (*p++ & 63);
            if (c > 255)
                c = '?';
        }
        out[o++] = c;
    }
    return o;
}

static BOOL wr(BPTR f, const void *d, LONG n)
{
    return Write(f, (APTR)d, n) == n;
}

/* one section (48 or 16 pixels) of the .ztheme */
static int section(BPTR f, Theme *t, int size, int ti, int nt, int *done, int total)
{
    LONG countpos;
    ULONG count = 0;
    int i;
    UBYTE *data = malloc(size * size), pal[256 * 3], pal2[256 * 3];
    if (!data)
        return -1;
    if (!wr(f, "ZTB1", 4)) {
        free(data);
        return -1;
    }
    countpos = Seek(f, 0, OFFSET_CURRENT);
    if (!wr(f, &count, 4)) {
        free(data);
        return -1;
    }
    for (i = 0; i < NICONS; i++) {
        static char p[700], g[700], s[160];
        UBYTE *im;
        int n, k;
        (*done)++;
        snprintf(s, sizeof(s), "%s (%d of %d): %s, %dx%d", t->name, ti, nt, icons[i].key, size, size);
        detail(s);
        zt_progress(*done, total);
        if (!zt_poll()) {
            free(data);
            return -2;
        }
        if (!pick(t, &icons[i], size, p) || !(im = load(p, size)))
            continue;
        if (size < 32 && is_grey(im, size * size)) {
            /* small places and devices drawn for panels in one colour:
             * the big coloured one, made small, fits Zorro better */
            for (k = 0; k < 5 && icons[i].names[k]; k++)
                if (find_icon(t, icons[i].names[k], 48, g)) {
                    UBYTE *big = load(g, 48), *sm;
                    if (big && (sm = shrink(big, 48, 48, size, size))) {
                        if (!is_grey(sm, size * size)) {
                            free(im);
                            im = sm;
                        } else
                            free(sm);
                    }
                    free(big);
                    break;
                }
        }
        n = to_indexed(im, size, size, matte, data, pal);
        free(im);
        if (n < 1)
            continue;
        for (k = 0; k < n * 3; k += 3) {
            pal2[k] = pal[k] * 6 / 10;
            pal2[k + 1] = pal[k + 1] * 6 / 10;
            pal2[k + 2] = pal[k + 2] * 6 / 10 + 60 > 255 ? 255 : pal[k + 2] * 6 / 10 + 60;
        }
        {
            UBYTE kl = strlen(icons[i].key), hd[7];
            hd[0] = icons[i].type;
            hd[1] = size >> 8; hd[2] = size;
            hd[3] = size >> 8; hd[4] = size;
            hd[5] = n >> 8; hd[6] = n;
            if (!wr(f, &kl, 1) || !wr(f, icons[i].key, kl) || !wr(f, hd, 7) || !wr(f, pal, n * 3) ||
                !wr(f, pal2, n * 3) || !wr(f, data, size * size)) {
                free(data);
                return -1;
            }
        }
        count++;
    }
    free(data);
    {
        LONG end = Seek(f, countpos, OFFSET_BEGINNING);
        if (!wr(f, &count, 4))
            return -1;
        Seek(f, end, OFFSET_BEGINNING);
        Seek(f, 0, OFFSET_END);
    }
    return count;
}

/* the .ztheme of one theme; FALSE with err */
static BOOL write_theme(Theme *t, const char *out, int size, int ti, int nt, int *done, int total,
                        char *err, int elen)
{
    BPTR f;
    const char *lic = licence_of(t);
    char *text = NULL;
    ULONG tl = 0;
    UBYTE nl = strlen(t->name);
    int n1, n2;
    if (lic) {
        ULONG max = 200000;
        if ((text = malloc(max + 200))) {
            int h = snprintf(text, 200, "The %s icon theme, converted for Zorro (%dx%d and 16x16). Its licence:\n\n",
                             t->name, size, size);
            tl = h + latin1(lic, text + h, max - h);
        }
    }
    if (!(f = Open((STRPTR)out, MODE_NEWFILE))) {
        free(text);
        snprintf(err, elen, "%s could not be written.", out);
        return FALSE;
    }
    if (!wr(f, "ZTP1", 4) || !wr(f, &nl, 1) || !wr(f, t->name, nl) || !wr(f, &tl, 4) || (tl && !wr(f, text, tl)) ||
        !wr(f, "\0", 1)) {
        free(text);
        Close(f);
        DeleteFile((STRPTR)out);
        snprintf(err, elen, "%s could not be written.\nIs the disk full?", out);
        return FALSE;
    }
    free(text);
    n1 = section(f, t, size, ti, nt, done, total);
    n2 = n1 >= 0 && wr(f, "\002" "16", 3) ? section(f, t, 16, ti, nt, done, total) : n1 < 0 ? n1 : -1;
    if (!Close(f) && n1 > 0 && n2 > 0)
        n2 = -1;                /* the last of it did not fit */
    if (n1 <= 0 || n2 <= 0) {
        DeleteFile((STRPTR)out);
        if (n1 == -2 || n2 == -2)
            snprintf(err, elen, "Stopped.");
        else if (n1 == 0)
            snprintf(err, elen, "%s has none of the icons Zorro uses.", t->name);
        else
            snprintf(err, elen, "%s could not be written.\nIs the disk full, or memory short?", out);
        return FALSE;
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */

static LONG zrexx(const char *cmd)
{
    struct MsgPort *reply, *port;
    struct RexxMsg *rm;
    LONG rc = -2;
    if (!RexxSysBase && !(RexxSysBase = (struct RxsLib *)OpenLibrary((STRPTR)"rexxsyslib.library", 36)))
        return -2;
    if (!(reply = CreateMsgPort()))
        return -2;
    if ((rm = CreateRexxMsg(reply, NULL, (STRPTR)"ZORRO"))) {
        rm->rm_Action = RXCOMM;
        if ((rm->rm_Args[0] = (STRPTR)CreateArgstring((STRPTR)cmd, strlen(cmd)))) {
            rc = -1;
            Forbid();
            if ((port = FindPort((STRPTR)"ZORRO"))) {
                PutMsg(port, (struct Message *)rm);
                rc = 0;
            }
            Permit();
            if (rc == 0) {
                WaitPort(reply);
                GetMsg(reply);
                rc = rm->rm_Result1;
            }
            DeleteArgstring((UBYTE *)rm->rm_Args[0]);
        }
        DeleteRexxMsg(rm);
    }
    DeleteMsgPort(reply);
    return rc;
}

static BOOL ask_file(char *out, ULONG len)
{
    struct Library *AslBase = OpenLibrary((STRPTR)"asl.library", 39);
    struct FileRequester *fr;
    BOOL ok = FALSE;
    if (!AslBase)
        return FALSE;
    if ((fr = AllocAslRequestTags(ASL_FileRequest,
                                  ASLFR_TitleText, (ULONG)"ZorroTheme: pick a Linux icon theme",
                                  ASLFR_InitialPattern, (ULONG)"#?.(tar|gz|tgz|xz|txz|bz2|tbz|tbz2|zip)",
                                  ASLFR_DoPatterns, TRUE,
                                  ASLFR_PositiveText, (ULONG)"Convert",
                                  ASLFR_RejectIcons, TRUE,
                                  TAG_DONE))) {
        if (AslRequest(fr, NULL) && fr->fr_File[0]) {
            strncpy(out, (char *)fr->fr_Drawer, len - 1);
            out[len - 1] = 0;
            ok = AddPart((STRPTR)out, fr->fr_File, len);
        }
        FreeAslRequest(fr);
    }
    CloseLibrary(AslBase);
    return ok;
}

int main(int argc, char **argv)
{
    static char from[512], to[512], err[400], s[600];
    LONG args[4] = { 0, 0, 0, 0 };
    struct RDArgs *rd = NULL;
    int size = 48, i, nb = 0, total, done = 0, made = 0, ti = 0;
    BOOL install = FALSE, ok = FALSE;

    (void)argv;
    if (!OpenDevice((STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)&treq, 0))
        TimerBase = treq.tr_node.io_Device;
    if (argc == 0) {
        /* from its icon: ask */
        if (!ask_file(from, sizeof(from)))
            goto out;
        install = FindPort((STRPTR)"ZORRO") != NULL;
    } else {
        if (!(rd = ReadArgs((STRPTR)"FROM/A,TO/K,SIZE/N/K,INSTALL/S", args, NULL))) {
            PrintFault(IoErr(), (STRPTR)"ZorroTheme");
            goto out;
        }
        strncpy(from, (char *)args[0], sizeof(from) - 1);
        if (args[1])
            strncpy(to, (char *)args[1], sizeof(to) - 1);
        if (args[2])
            size = *(LONG *)args[2];
        install = args[3] != 0;
        shell = !install;
        if (size < 24 || size > 128) {
            PutStr((STRPTR)"ZorroTheme: SIZE is 24 to 128\n");
            goto out;
        }
    }
    {
        /* the archive's name up to its first dot, for a theme at its top */
        const char *b;
        int n = strlen(from);
        /* "Work:Papirus/" is the drawer; for "Work:" the volume's name */
        while (n > 1 && from[n - 1] == '/' && from[n - 2] != '/' && from[n - 2] != ':')
            from[--n] = 0;
        b = (const char *)FilePart((STRPTR)from);
        if (!*b)
            b = from;
        n = 0;
        while (b[n] && b[n] != ':' && b[n] != '.' && n < (int)sizeof(fromname) - 1)
            n++;
        memcpy(fromname, b, n);
        fromname[n] = 0;
    }
    if (!to[0]) {
        if (install) {
            BPTR l = CreateDir((STRPTR)"T:ZorroTheme");
            if (l)
                UnLock(l);
            strcpy(to, "T:ZorroTheme");
        } else {
            strcpy(to, from);
            *PathPart((STRPTR)to) = 0;
        }
    }
    snprintf(s, sizeof(s), "Reading %s...", FilePart((STRPTR)from));
    zt_status(s);
    if (!open_window("ZorroTheme - Icon Theme")) {
        PutStr((STRPTR)"ZorroTheme: no window\n");
        goto out;
    }
    if (!src_open(from, err, sizeof(err)))
        goto fail;
    if (!src_scan(err, sizeof(err)))
        goto fail;
    find_themes();
    for (i = 0; i < nthemes; i++)
        if (strcasecmp(basename_of(themes[i].root), "hicolor") && strcasecmp(basename_of(themes[i].root), "default") &&
            themes[i].name[0])
            themes[i].build = TRUE, nb++;
    if (!nb) {
        snprintf(err, sizeof(err), "%s has no icon theme in it\n(no index.theme with its folders).", FilePart((STRPTR)from));
        goto fail;
    }
    if (src_is_dir()) {
        /* a folder: only the icon folders the themes name are read */
        int nd = 0, k = 0, j;
        for (i = 0; i < nthemes; i++)
            nd += themes[i].ndirs;
        zt_status("Looking through the theme folders...");
        for (i = 0; i < nthemes; i++)
            for (j = 0; j < themes[i].ndirs; j++) {
                char d[700];
                if (strstr(themes[i].dirs[j].name, "symbolic"))
                    continue;
                snprintf(d, sizeof(d), "%s%s%s", themes[i].root, themes[i].root[0] ? "/" : "", themes[i].dirs[j].name);
                detail(d);
                zt_progress(++k, nd);
                if (!src_list_dir(d)) {
                    strcpy(err, "Stopped.");
                    goto fail;
                }
            }
    }
    if (nb > 1) {
        snprintf(s, sizeof(s), "%d icon themes found.", nb);
        zt_status(s);
        if (!choose())
            goto out;
        nb = 0;
        for (i = 0; i < nthemes; i++)
            if (themes[i].build)
                nb++;
    }
    /* what is needed of each, then read it */
    for (i = 0; i < nthemes; i++)
        make_chain(i);
    for (i = 0; i < nthemes; i++) {
        int k, sz, n;
        static char p[700];
        if (!themes[i].build)
            continue;
        for (k = 0; k < NICONS; k++)
            for (sz = 0; sz < 2; sz++)
                if (pick(&themes[i], &icons[k], sz ? 16 : size, p))
                    ent_want(p);
        for (k = 0; k < NICONS; k++)
            for (n = 0; n < 5 && icons[k].names[n]; n++)
                if (find_icon(&themes[i], icons[k].names[n], 48, p)) {
                    ent_want(p);
                    break;
                }
    }
    snprintf(s, sizeof(s), "Reading the icons from %s...", FilePart((STRPTR)from));
    zt_status(s);
    detail("");
    lastlevel = ~0UL;
    zt_progress(0, 1);
    if (!src_fetch(err, sizeof(err)))
        goto fail;
    /* the icons */
    total = nb * NICONS * 2;
    zt_status(nb > 1 ? "Making the icons of the themes..." : "Making the icons...");
    lastlevel = ~0UL;
    for (i = 0; i < nthemes; i++) {
        char out[600];
        if (!themes[i].build)
            continue;
        ti++;
        strcpy(out, to);
        snprintf(s, sizeof(s), "%s.ztheme", themes[i].name);
        AddPart((STRPTR)out, (STRPTR)s, sizeof(out));
        if (!write_theme(&themes[i], out, size, ti, nb, &done, total, err, sizeof(err))) {
            if (stopped)
                goto fail;
            /* one without icons: the others still go */
            if (nb == 1)
                goto fail;
            continue;
        }
        made++;
        if (install) {
            char cmd[700];
            snprintf(s, sizeof(s), "Installing %s in Zorro...", themes[i].name);
            zt_status(s);
            snprintf(cmd, sizeof(cmd), "INSTALLTHEME \"%s\"", out);
            if (zrexx(cmd) != 0) {
                snprintf(err, sizeof(err), "Zorro could not install %s.\nThe converted theme is in\n%s", themes[i].name, out);
                goto fail;
            }
            DeleteFile((STRPTR)out);
        }
    }
    if (!made)
        goto fail;
    if (install) {
        /* the first chosen one in use */
        for (i = 0; i < nthemes; i++)
            if (themes[i].build) {
                char cmd[100];
                snprintf(cmd, sizeof(cmd), "USETHEME %s", themes[i].name);
                zrexx(cmd);
                break;
            }
        DeleteFile((STRPTR)"T:ZorroTheme");
    } else {
        snprintf(s, sizeof(s), "%d icon theme%s converted, in\n%s\n\n"
                               "Zorro installs a .ztheme with a double-click,\n"
                               "or View > Icon Theme > Install...", made, made == 1 ? "" : "s", to);
        message(s);
    }
    ok = TRUE;
    goto out;
fail:
    if (!stopped || strcmp(err, "Stopped."))
        message(err[0] ? err : "The theme could not be converted.");
out:
    close_window();
    src_close();
    ent_free_all();
    if (rd)
        FreeArgs(rd);
    if (RexxSysBase)
        CloseLibrary((struct Library *)RexxSysBase);
    if (TimerBase)
        CloseDevice((struct IORequest *)&treq);
    return ok ? RETURN_OK : RETURN_WARN;
}
