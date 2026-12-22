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
    else if (!Stricmp((STRPTR)k, (STRPTR)"Split"))        zprefs.split = n;
    else if (!Stricmp((STRPTR)k, (STRPTR)"Preview"))      zprefs.preview = n != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"ShowIconFiles"))zprefs.showinfo = n != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"ReopenWindows"))zprefs.session = n != 0;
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
    if (!(fh = Open((STRPTR)"ENV:Zorro/Zorro.prefs", MODE_OLDFILE)))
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

static void write_to(const char *file)
{
    BPTR fh = Open((STRPTR)file, MODE_NEWFILE);
    int i;
    if (!fh)
        return;
    FPrintf(fh, (STRPTR)"# Zorro settings\n");
    FPrintf(fh, (STRPTR)"WindowLeft=%ld\nWindowTop=%ld\nWindowWidth=%ld\nWindowHeight=%ld\n",
            (LONG)zprefs.x, (LONG)zprefs.y, (LONG)zprefs.w, (LONG)zprefs.h);
    FPrintf(fh, (STRPTR)"Split=%ld\nPreview=%ld\nShowIconFiles=%ld\n",
            (LONG)zprefs.split, (LONG)zprefs.preview, (LONG)zprefs.showinfo);
    FPrintf(fh, (STRPTR)"ReopenWindows=%ld\n", (LONG)zprefs.session);
    FPrintf(fh, (STRPTR)"IconTheme=%s\n", (ULONG)ztheme);
    for (i = 0; i < ZPANES; i++) {
        FPrintf(fh, (STRPTR)"Pane%ldView=%ld\nPane%ldSort=%ld\nPane%ldReverse=%ld\n",
                (LONG)i, (LONG)zprefs.view[i], (LONG)i, (LONG)zprefs.sort[i], (LONG)i, (LONG)zprefs.rev[i]);
        if (zprefs.path[i][0])
            FPrintf(fh, (STRPTR)"Pane%ldPath=%s\n", (LONG)i, (ULONG)zprefs.path[i]);
    }
    Close(fh);
}

void prefs_save(void)
{
    BPTR l;
    if ((l = CreateDir((STRPTR)"ENV:Zorro"))) UnLock(l);
    if ((l = CreateDir((STRPTR)"ENVARC:Zorro"))) UnLock(l);
    write_to("ENV:Zorro/Zorro.prefs");
    write_to("ENVARC:Zorro/Zorro.prefs");
}
