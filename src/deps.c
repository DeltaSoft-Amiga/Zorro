/*
 * Zorro - the other software some features need, and what to tell the
 * user when it is missing (instead of a bare error).
 *
 * Nothing here is needed to start Zorro: each check is made when the
 * feature is used, and Project > Requirements lists them all.
 */
#include <exec/libraries.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/dostags.h>
#include <proto/utility.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "zorro.h"
#include "webpaths.h"
#include "progpaths.h"
#include "cmd.h"

static const struct {
    const char *name;       /* what it is */
    const char *forwhat;    /* what in Zorro needs it */
    const char *howto;      /* where to get it */
    const char *line;       /* one line for the Requirements list */
} dep[DEP_COUNT] = {
    { "A TCP/IP stack (bsdsocket.library)",
      "FTP, SFTP and SMB (network folders)",
      "AmigaOS 3.2 has none of its own. Install and start one:\n"
      "Roadshow (recommended, www.roadshow-amiga.com), AmiTCP_NG,\n"
      "AmiNetXDuo, Miami or another. It must be running (online) when you connect.",
      "TCP/IP stack: FTP, SFTP, SMB (Roadshow, AmiTCP...)" },
    { "AmiSSL 5 (amisslmaster.library)",
      "SFTP (its encryption)",
      "It is in Zorro's package: open Extras/AmiSSL and start\n"
      "Install-AmiSSL. Newer ones: Aminet util/libs/AmiSSL-v5-OS3.",
      "AmiSSL 5: SFTP (Zorro's package, Extras)" },
    { "XAD (xadmaster.library 12+)",
      "opening archives (LhA, Zip, RAR, 7-Zip...) and disk images\n"
      "like folders, and Extract",
      "Get util/arc/xadmaster020.lha from Aminet, unpack it and\n"
      "start its Install, or Install-Zorro again and show it the drawer.",
      "XAD: open archives (Aminet util/arc/xadmaster)" },
    { "DAControl (C:DAControl, DEVS:trackfile.device)",
      "mounting ADF and HDF disk images as disks",
      "AmigaOS 3.2 installs both (from its DiskDoctor disk). If they\n"
      "were removed, copy C/DAControl and Devs/trackfile.device back\n"
      "from that disk or the 3.2 CD. Without them, images open with XAD.",
      "DAControl: mount disk images (AmigaOS 3.2)" },
    { "LhA (C:LhA)",
      "Compress... to .lha archives",
      "Get LhA from Aminet (util/arc/lha.run), run it and copy the\n"
      "LhA program for your CPU to C:LhA.",
      "LhA: make .lha archives (Aminet util/arc/lha)" },
    { "Zip (C:Zip)",
      "Compress... to .zip archives",
      "It is in Zorro's package: copy Extras/Zip/Zip to C:",
      "Zip: make .zip archives (Zorro's package, Extras)" },
    { "A web browser (Tachyon)",
      "Web Browser in the menus, web pages and HTML files",
      "Tachyon is in Zorro's package: start Install-Zorro again, or\n"
      "copy Extras/Tachyon to SYS:Internet and C/zweb to C:. It needs\n"
      "MUI (muidev.de), an FPU, a TCP/IP stack and AmiSSL. For another\n"
      "browser put its full path in ENVARC:Zorro/Browser.",
      "Tachyon: web pages (Zorro's package, Extras)" },
};

static BOOL have_lib(const char *name, LONG ver)
{
    struct Library *b = OpenLibrary((STRPTR)name, ver);
    if (!b)
        return FALSE;
    CloseLibrary(b);
    return TRUE;
}

static BOOL have_file(const char *name)
{
    BPTR l = Lock((STRPTR)name, SHARED_LOCK);
    if (!l)
        return FALSE;
    UnLock(l);
    return TRUE;
}

/* C:zweb, and a browser for it to start: the same places it looks in */
static BOOL find_browser(char *path, LONG len)
{
    static const char *usual[] = { WEB_USUAL, NULL };
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR win = me->pr_WindowPtr;
    LONG n;
    BOOL ok;
    int i;
    path[0] = 0;
    if (!have_file("C:zweb"))
        return FALSE;
    me->pr_WindowPtr = (APTR)-1;        /* Work: and Tachyon: need not exist */
    n = GetVar((STRPTR)"Zorro/Browser", (STRPTR)path, len, 0);
    while (n > 0 && (path[n - 1] == '\n' || path[n - 1] == ' '))
        path[--n] = 0;
    ok = n > 0 && have_file(path);
    for (i = 0; !ok && usual[i]; i++)
        if ((ok = have_file(usual[i])))
            snprintf(path, len, "%s", usual[i]);
    me->pr_WindowPtr = win;
    return ok;
}

BOOL deps_have(int d)
{
    switch (d) {
    case DEP_TCPIP:     return have_lib("bsdsocket.library", 4);
    case DEP_AMISSL:    return have_lib("amisslmaster.library", 5);
    case DEP_XAD:       return have_lib("xadmaster.library", 12);
    case DEP_DACONTROL: return have_file("C:DAControl") && have_file("DEVS:trackfile.device");
    case DEP_LHA:       return have_file("C:LhA");
    case DEP_ZIP:       return have_file("C:Zip");
    case DEP_BROWSER: {
        char path[256];
        return find_browser(path, sizeof(path));
    }
    }
    return TRUE;
}

/* tell what is missing, what needs it and where to get it */
void deps_missing(int d)
{
    char msg[700];
    if (d < 0 || d >= DEP_COUNT)
        return;
    snprintf(msg, sizeof(msg), "%s is missing.\n\nZorro needs it for %s.\n\n%s",
             dep[d].name, dep[d].forwhat, dep[d].howto);
    gui_message("Zorro - Missing Software", msg);
}

/* TRUE if d is there; otherwise says so and gives FALSE */
BOOL deps_need(int d)
{
    if (deps_have(d))
        return TRUE;
    deps_missing(d);
    return FALSE;
}

/* Project > Requirements: everything at once */
void deps_report(void)
{
    char msg[900];
    int d, len, miss = 0;
    len = snprintf(msg, sizeof(msg), "Software Zorro uses for some features:\n\n");
    for (d = 0; d < DEP_COUNT && len < (int)sizeof(msg) - 1; d++) {
        BOOL ok = deps_have(d);
        if (!ok)
            miss++;
        len += snprintf(msg + len, sizeof(msg) - len, "%s  %s\n", ok ? "[ok]" : "[MISSING]", dep[d].line);
    }
    if (len < (int)sizeof(msg) - 1)
        snprintf(msg + len, sizeof(msg) - len, miss ?
                 "\nZorro works without the missing ones; only the\n"
                 "features named need them." :
                 "\nEverything is installed.");
    gui_message("Zorro - Requirements", msg);
}

/* ------------------------------------------------------------------ */
/* Zorro's own small programs, installed next to it                    */

static BOOL start_tool(const char *prog, const char *args)
{
    char cmd[320];
    ULONG n;
    BPTR nil, l;
    snprintf(cmd, sizeof(cmd), "PROGDIR:%s", prog);
    if (!(l = Lock((STRPTR)cmd, SHARED_LOCK)))
        return FALSE;
    /* the full path: PROGDIR: is ours, not the new process's */
    cmd[0] = '"';
    if (!NameFromLock(l, (STRPTR)cmd + 1, sizeof(cmd) - 32)) {
        UnLock(l);
        return FALSE;
    }
    UnLock(l);
    n = strlen(cmd);
    snprintf(cmd + n, sizeof(cmd) - n, args ? "\" %s" : "\"", args);
    nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
    if (SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, 0, SYS_Asynch, TRUE,
                   NP_StackSize, 16384, TAG_DONE) == -1) {
        if (nil)
            Close(nil);
        return FALSE;
    }
    return TRUE;
}

/* the tools whose windows have "Start with Zorro" marked (src/ztools/zt.h): hidden, and one that runs stays */
void tools_start(void)
{
    static const char *const t[] = { "ZorroKeys", "ZorroHistory", "ZorroShot" };
    char p[40];
    UWORD i;
    for (i = 0; i < 3; i++) {
        BPTR l;
        snprintf(p, sizeof(p), "ENV:Zorro/Start-%s", t[i]);
        if ((l = Lock((STRPTR)p, SHARED_LOCK))) {
            UnLock(l);
            start_tool(t[i], "KEEP");
        }
    }
}

void tool_run(const char *prog, const char *args)
{
    if (!start_tool(prog, args)) {
        char msg[120];
        snprintf(msg, sizeof(msg), "%s was not found next to Zorro.\nInstall-Zorro puts it there.", prog);
        gui_message("Zorro", msg);
    }
}

/* the web browser: C:zweb brings it to the front, or starts it */
void web_run(void)
{
    char path[256];
    BPTR nil;
    if (!find_browser(path, sizeof(path))) {
        deps_missing(DEP_BROWSER);
        return;
    }
    /* Tachyon started without a Shell cannot say itself why it does not open */
    if (!Stricmp(FilePart((STRPTR)path), (STRPTR)"Tachyon") && !have_lib("muimaster.library", 0)) {
        gui_message("Zorro - Missing Software",
                    "Tachyon, the web browser, needs MUI 3.8 or 5\n"
                    "(muimaster.library), and it is not installed.\n\n"
                    "Get it from muidev.de, install it and start the Amiga again.");
        return;
    }
    nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
    if (SystemTags((STRPTR)"C:zweb", SYS_Input, (ULONG)nil, SYS_Output, 0, SYS_Asynch, TRUE,
                   NP_StackSize, 16384, TAG_DONE) == -1) {
        if (nil)
            Close(nil);
        gui_message("Zorro", "C:zweb could not be started.");
    }
}

/* AmiPart, iGame: where it is */
static BOOL prog_find(const char *name, char *path, ULONG len)
{
    static const char *const usual[] = { PROG_DRAWERS, NULL };
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR wp = me->pr_WindowPtr;
    char var[40];
    BPTR l = 0;
    LONG n;
    int i;
    me->pr_WindowPtr = (APTR)-1;        /* no "please insert volume" */
    snprintf(var, sizeof(var), PROG_VAR, name);
    n = GetVar((STRPTR)var, (STRPTR)path, len, 0);
    while (n > 0 && (path[n - 1] == '\n' || path[n - 1] == ' '))
        path[--n] = 0;
    if (n > 0)
        l = Lock((STRPTR)path, SHARED_LOCK);
    for (i = 0; !l && usual[i]; i++) {
        snprintf(path, len, "%s%s/%s", usual[i], name, name);
        l = Lock((STRPTR)path, SHARED_LOCK);
    }
    if (l)
        UnLock(l);
    me->pr_WindowPtr = wp;
    return l != 0;
}

void prog_run(const char *name)
{
    char path[256], msg[200];
    if (!prog_find(name, path, sizeof(path))) {
        snprintf(msg, sizeof(msg), "%s is not installed.\n\nTools > Check for New Version fetches it\nfrom the page of its makers.", name);
        gui_message("Zorro - Missing Software", msg);
    } else if (!strcmp(name, "iGame") && !have_lib("muimaster.library", 0))
        gui_message("Zorro - Missing Software", "iGame needs MUI 3.8 or 5 (muimaster.library),\nand it is not installed.\n\n"
                    "Get it from muidev.de, install it and start the Amiga again.");
    else if (!wb_open(path, NULL)) {
        snprintf(msg, sizeof(msg), "%s could not be started.", name);
        gui_message("Zorro", msg);
    }
}

/* the items of the Tools menu, and their programs */
static const struct { UWORD cmd; const char *prog; } tool[] = {
    { CMD_DISKTOOL, "ZorroDisk" }, { CMD_HISTORY, "ZorroHistory" }, { CMD_SCREENSHOT, "ZorroShot" }, { CMD_KEYBOARD, "ZorroKeys" },
    { CMD_METER, "ZorroMeter" }, { CMD_NETWORK, "ZorroNet" }, { CMD_CLIPKEYS, "ZorroClip" }, { CMD_REPORT, "ZorroReport" },
    { CMD_NEWVERSION, "ZorroUpdate" }, { CMD_WEBBROWSER, NULL }, { CMD_AMIPART, "AmiPart" }, { CMD_IGAME, "iGame" }
};
#define TOOLS (sizeof(tool) / sizeof(tool[0]))
static ULONG missing;                   /* a bit for each */
static BOOL looked;

BOOL tools_changed(void)
{
    ULONG m = 0;
    UWORD i;
    BOOL y;
    char p[256];
    for (i = 0; i < TOOLS; i++) {
        BOOL here;
        if (!tool[i].prog)
            here = find_browser(p, sizeof(p));
        else if (strncmp(tool[i].prog, "Zorro", 5))
            here = prog_find(tool[i].prog, p, sizeof(p));
        else {
            BPTR l;
            snprintf(p, sizeof(p), "PROGDIR:%s", tool[i].prog);
            if ((l = Lock((STRPTR)p, SHARED_LOCK)))
                UnLock(l);
            here = l != 0;
        }
        if (!here)
            m |= 1UL << i;
    }
    y = looked && m != missing;
    missing = m;
    looked = TRUE;
    return y;
}

BOOL tool_missing(ULONG cmd)
{
    UWORD i;
    if (!looked)
        tools_changed();
    for (i = 0; i < TOOLS; i++)
        if (tool[i].cmd == cmd)
            return (missing >> i) & 1;
    return FALSE;
}

/* once a week, if the user asked for it: is there a new version?
 * ZorroUpdate wrote the file; it shows itself only if there is one */
void update_check(void)
{
    char line[64];
    struct DateStamp ds;
    BOOL on = FALSE;
    LONG last = 0;
    BPTR fh = Open((STRPTR)"ENVARC:Zorro/Update.prefs", MODE_OLDFILE);
    if (!fh)
        return;
    while (FGets(fh, (STRPTR)line, sizeof(line) - 1)) {
        if (!strncmp(line, "auto=", 5))
            on = line[5] == '1';
        else if (!strncmp(line, "last=", 5))
            last = atol(line + 5);
    }
    Close(fh);
    DateStamp(&ds);
    if (on && (ds.ds_Days - last >= 7 || ds.ds_Days < last))
        start_tool("ZorroUpdate", "AUTO");
}
