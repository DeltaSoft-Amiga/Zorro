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
#include <string.h>
#include <stdio.h>

#include "zorro.h"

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
      "Get AmiSSL 5 for AmigaOS 3 from Aminet (search \"AmiSSL\")\n"
      "or github.com/jens-maus/amissl, run its installer and try again.",
      "AmiSSL 5: SFTP (Aminet util/libs/AmiSSL-v5-OS3)" },
    { "XAD (xadmaster.library 12+)",
      "opening archives (LhA, Zip, RAR, 7-Zip...) and disk images\n"
      "like folders, and Extract",
      "Get xadmaster from Aminet (search \"xadmaster\"), copy\n"
      "xadmaster.library to LIBS: and its clients to LIBS:xad.",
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
      "Get Info-ZIP Zip from Aminet (search \"zip\" in util/arc) and\n"
      "copy the zip program to C:Zip.",
      "Zip: make .zip archives (Aminet util/arc)" },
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

BOOL deps_have(int d)
{
    switch (d) {
    case DEP_TCPIP:     return have_lib("bsdsocket.library", 4);
    case DEP_AMISSL:    return have_lib("amisslmaster.library", 5);
    case DEP_XAD:       return have_lib("xadmaster.library", 12);
    case DEP_DACONTROL: return have_file("C:DAControl") && have_file("DEVS:trackfile.device");
    case DEP_LHA:       return have_file("C:LhA");
    case DEP_ZIP:       return have_file("C:Zip");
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
