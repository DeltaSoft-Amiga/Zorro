/*
 * Zorro - settings, kept between runs in ENV:Zorro/Zorro.prefs and
 * ENVARC:Zorro/Zorro.prefs as plain "Key=Value" lines.
 */
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "zorro.h"

ZPrefs zprefs;

static void set_value(const char *k, const char *v)
{
    int n = atoi(v);
    if (!Stricmp((STRPTR)k, (STRPTR)"WindowLeft"))        zprefs.x = n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"WindowTop"))    zprefs.y = n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"WindowWidth"))  zprefs.w = n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"WindowHeight")) zprefs.h = n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"ScreenWidth"))  zprefs.sw = n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"ScreenHeight")) zprefs.sh = n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"Split"))        zprefs.split = n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"Preview"))      zprefs.preview = n != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"ShowIconFiles"))zprefs.showinfo = n != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"ReopenWindows"))zprefs.session = n != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"ZorroClip"))    zprefs.noclip = n == 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"Thumbnails"))   zprefs.nothumbs = n == 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"IconSize"))     zprefs.iconsize = n < 50 || n > 200 ? 0 : n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"NetworkLimit")) zprefs.netlimit = n < 0 || n > 65000 ? 0 : n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"IconTheme"))    xstrlcpy(zprefs.theme, v, sizeof(zprefs.theme));
    else if (!Strnicmp((STRPTR)k, (STRPTR)"Pane", 4) && k[4] >= '0' && k[4] < '0' + ZPANES) {
        int i = k[4] - '0';
        const char *f = k + 5;
        if (!Stricmp((STRPTR)f, (STRPTR)"View"))         zprefs.view[i] = n;
        else if (!Stricmp((STRPTR)f, (STRPTR)"Sort"))    zprefs.sort[i] = n;
        else if (!Stricmp((STRPTR)f, (STRPTR)"Reverse")) zprefs.rev[i] = n != 0;
        else if (!Stricmp((STRPTR)f, (STRPTR)"Path"))    xstrlcpy(zprefs.path[i], v, sizeof(zprefs.path[i]));
    }
}

void prefs_load(void)
{
    BPTR fh;
    char line[ZPATH_MAX + 32];
    memset(&zprefs, 0, sizeof(zprefs));
    if (!(fh = safe_read("ENV:Zorro/Zorro.prefs")) && !(fh = safe_read("ENVARC:Zorro/Zorro.prefs")))
        return;
    while (FGets(fh, (STRPTR)line, sizeof(line))) {
        char *eq = strchr(line, '='), *nl;
        if ((nl = strchr(line, '\n'))) *nl = 0;
        if (!eq || line[0] == '#' || line[0] == ';')
            continue;
        *eq = 0;
        set_value(line, eq + 1);
    }
    Close(fh);
}

static ULONG put(char *out, ULONG n, ULONG len, const char *key, int pane, const char *sub, LONG v)
{
    if (n >= len)
        return n;
    if (pane >= 0)
        return n + snprintf(out + n, len - n, "%s%d%s=%ld\n", key, pane, sub, (long)v);
    return n + snprintf(out + n, len - n, "%s=%ld\n", key, (long)v);
}

void prefs_save(void)
{
    static char out[ZPANES * (ZPATH_MAX + 80) + 700];
    ULONG n;
    BPTR l;
    int i;
    n = snprintf(out, sizeof(out), "# Zorro settings\nIconTheme=%s\n", ztheme);
    n = put(out, n, sizeof(out), "WindowLeft", -1, "", zprefs.x);
    n = put(out, n, sizeof(out), "WindowTop", -1, "", zprefs.y);
    n = put(out, n, sizeof(out), "WindowWidth", -1, "", zprefs.w);
    n = put(out, n, sizeof(out), "WindowHeight", -1, "", zprefs.h);
    n = put(out, n, sizeof(out), "ScreenWidth", -1, "", zprefs.sw);
    n = put(out, n, sizeof(out), "ScreenHeight", -1, "", zprefs.sh);
    n = put(out, n, sizeof(out), "Split", -1, "", zprefs.split);
    n = put(out, n, sizeof(out), "Preview", -1, "", zprefs.preview);
    n = put(out, n, sizeof(out), "ShowIconFiles", -1, "", zprefs.showinfo);
    n = put(out, n, sizeof(out), "ReopenWindows", -1, "", zprefs.session);
    n = put(out, n, sizeof(out), "ZorroClip", -1, "", !zprefs.noclip);
    n = put(out, n, sizeof(out), "Thumbnails", -1, "", !zprefs.nothumbs);
    n = put(out, n, sizeof(out), "IconSize", -1, "", zprefs.iconsize);
    n = put(out, n, sizeof(out), "NetworkLimit", -1, "", zprefs.netlimit);
    for (i = 0; i < ZPANES; i++) {
        n = put(out, n, sizeof(out), "Pane", i, "View", zprefs.view[i]);
        n = put(out, n, sizeof(out), "Pane", i, "Sort", zprefs.sort[i]);
        n = put(out, n, sizeof(out), "Pane", i, "Reverse", zprefs.rev[i]);
        if (zprefs.path[i][0] && n < sizeof(out))
            n += snprintf(out + n, sizeof(out) - n, "Pane%dPath=%s\n", i, zprefs.path[i]);
    }
    if (n >= sizeof(out))
        return;                         /* never half a file */
    if ((l = CreateDir((STRPTR)"ENV:Zorro"))) UnLock(l);
    if ((l = CreateDir((STRPTR)"ENVARC:Zorro"))) UnLock(l);
    safe_write("ENVARC:Zorro/Zorro.prefs", out, n);
    plain_write("ENV:Zorro/Zorro.prefs", out, n);
}
