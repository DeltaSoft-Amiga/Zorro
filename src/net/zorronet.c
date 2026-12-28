/*
 * ZorroNet - network settings for AmigaOS 3.2 and the TCP/IP stacks
 *
 * Roadshow, AmiTCP_NG and AmiNetXDuo keep the same text files and take the
 * same commands and calls; for them one window has
 *   DEVS:NetInterfaces/<name>       an interface: device, unit, DHCP or a
 *                                   fixed address (SYS:Storage/NetInterfaces
 *                                   holds the ones not started at boot)
 *   DEVS:Internet/routes            the default gateway ("DEFAULT=...")
 *   DEVS:Internet/name_resolution   the DNS servers ("nameserver ...")
 *   ENV(ARC):Sys/Wireless.prefs     the Wi-Fi network, for WirelessManager
 * and shows what each interface is doing now. Apply starts the interface
 * again with the new settings. AmiTCP_NG does not read the two files in
 * DEVS:Internet: there gateway= and nameserver= go into the interface's.
 *
 * Miami, Genesis, AmiTCP, AmiBSDNet and the emulation in UAE have settings
 * of their own: ZorroNet shows the addresses, tests the connection and
 * opens the stack's own program (do_options).
 *
 * Lines ZorroNet does not know stay as they are; the ones it sets are
 * written at the end of the file. The file as it was goes to
 * ENVARC:ZorroNet/<name>.old first.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/icclass.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/string.h>
#include <gadgets/integer.h>
#include <gadgets/checkbox.h>
#include <gadgets/chooser.h>
#include <gadgets/listbrowser.h>
#include <images/label.h>
#include <devices/newstyle.h>
#include <devices/timer.h>
#include <libraries/bsdsocket.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/string.h>
#include <proto/integer.h>
#include <proto/checkbox.h>
#include <proto/chooser.h>
#include <proto/listbrowser.h>
#include <proto/label.h>
#include <proto/bsdsocket.h>
#include <proto/timer.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netdb.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* text fields with Ctrl+C, X, V and A (strfield.c) */
struct IClass *sf_class(void);
struct IClass *nf_class(void);
void sf_cleanup(void);
void gui_pasted(void) {}
#include "../strfield.h"

static const char ver[] __attribute__((used)) = "$VER: ZorroNet 0.32 (24.12.2026)";

/* ReAction and the buffers here need more than the 4 KB of a plain
 * "Run": libnix's swapstack moves us to a bigger stack (without it the
 * window showed wrong things after a Save) */
extern void __stkinit(void);
void *__stkinit_ref = __stkinit;
unsigned long __stack = 32768;

struct Library *SocketBase;
struct Device *TimerBase;       /* only while the speed test runs */

#include "stack.h"

/* ------------------------------------------------------------------ */
/* SANA-II wireless (devices/sana2wireless.h, Neil Cafferkey)          */

#define SANA2_MAX_ADDR_BYTES 16
struct IOSana2Req {
    struct IORequest ios2_Req;
    ULONG ios2_WireError;
    ULONG ios2_PacketType;
    UBYTE ios2_SrcAddr[SANA2_MAX_ADDR_BYTES];
    UBYTE ios2_DstAddr[SANA2_MAX_ADDR_BYTES];
    ULONG ios2_DataLength;
    VOID *ios2_Data;
    VOID *ios2_StatData;
    VOID *ios2_BufferManagement;
};
#define S2_GETSIGNALQUALITY 0xc010
#define S2_GETNETWORKS      0xc011
#define S2INFO_SSID         (TAG_USER + 0)
#define S2INFO_Encryption   (TAG_USER + 4)
#define S2INFO_Signal       (TAG_USER + 8)
#define S2INFO_WPAInfo      (TAG_USER + 12)
#define S2ENC_NONE 0
#define S2ENC_WEP  1

#ifndef S2_CopyToBuff
#define S2_Dummy        (TAG_USER + 0xb0000)
#define S2_CopyToBuff   (S2_Dummy + 1)
#define S2_CopyFromBuff (S2_Dummy + 2)
#endif

/* ------------------------------------------------------------------ */
/* the settings                                                        */

#define MAXIF   16
#define MAXDEV  48
#define MAXNET  32
#define LINE    256

enum { MODE_DHCP, MODE_MANUAL, MODE_AUTO, MODE_PEER };   /* PEER: PPP gets it from the other end */

typedef struct {
    char name[32];
    char file[160];             /* where its file is now ("" = new) */
    BOOL atboot;                /* in DEVS:NetInterfaces */
    char device[64];
    LONG unit;
    int  mode, filemode;        /* as shown; as in the file */
    char addr[16], mask[16];
    char gw[16], dns[2][16];    /* in its own file: AmiTCP_NG, AmiNetXDuo */
    BOOL wireless, wchecked;
    /* now */
    BOOL ours;                  /* ZorroNet wrote the file */
    BOOL live;
    char livename[32];          /* its name in the stack; a new name counts after a restart */
    LONG state;
    char livedev[64];           /* what Roadshow runs it with */
    LONG liveunit;
    char liveaddr[16], livemask[16];
    BOOL dynamic;
    ULONG bps;                  /* the speed of the card, bits a second; 0 = not known */
    char now[64];
} Iface;

static Iface ifs[MAXIF];
static int   nifs, cur = -1;
static char  gateway[16], dns1[16], dns2[16], livegw[16];
static char  ssid[40], psk[72], ssid0[40], psk0[72];   /* ..0: as in the file */
static char  devnames[MAXDEV][40];
static int   ndevs;

typedef struct {
    char ssid[34];
    LONG signal;
    int  enc;                   /* 0 open, 1 WEP, 2 WPA */
    char row[3][24];
} Net;
static Net nets[MAXNET];
static int nnets;

static char msg[160], stacktext[80];

#define HEADER  "# set by ZorroNet"
#define IFDIR   "DEVS:NetInterfaces"
#define OFFDIR  "SYS:Storage/NetInterfaces"
#define ROUTES  "DEVS:Internet/routes"
#define RESOLV  "DEVS:Internet/name_resolution"
#define WPREFS  "Sys/Wireless.prefs"

/* ------------------------------------------------------------------ */
/* small things                                                        */

static void trim(char *s)
{
    char *e, *b = s;
    while (*b == ' ' || *b == '\t')
        b++;
    if (b != s)
        memmove(s, b, strlen(b) + 1);
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n' || e[-1] == '\r'))
        *--e = 0;
}

/* a dotted IPv4 address; "" is fine where allowed */
static BOOL ip_ok(const char *s, BOOL empty_ok)
{
    int parts = 0, n = -1;
    if (!*s)
        return empty_ok;
    for (;; s++) {
        if (*s >= '0' && *s <= '9') {
            n = (n < 0 ? 0 : n) * 10 + (*s - '0');
            if (n > 255)
                return FALSE;
        } else if (*s == '.' || !*s) {
            if (n < 0)
                return FALSE;
            parts++;
            n = -1;
            if (!*s)
                break;
        } else
            return FALSE;
    }
    return parts == 4;
}

static BOOL exists(const char *p)
{
    BPTR l = Lock((STRPTR)p, SHARED_LOCK);
    if (l)
        UnLock(l);
    return l != 0;
}

static void ensure_dir(const char *p)
{
    BPTR l;
    if (!exists(p) && (l = CreateDir((STRPTR)p)))
        UnLock(l);
}

/* the whole of a small text file, 0-terminated (FreeVec it) */
static char *slurp(const char *path)
{
    BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
    char *buf = NULL;
    LONG n;
    if (!fh)
        return NULL;
    Seek(fh, 0, OFFSET_END);
    n = Seek(fh, 0, OFFSET_BEGINNING);
    if (n >= 0 && n < 65536 && (buf = AllocVec(n + 1, MEMF_CLEAR))) {
        if (Read(fh, buf, n) != n) {
            FreeVec(buf);
            buf = NULL;
        }
    }
    Close(fh);
    return buf;
}

static BOOL copy_file(const char *from, const char *to)
{
    char *b = slurp(from);
    BPTR fh;
    BOOL ok = FALSE;
    if (!b)
        return FALSE;
    if ((fh = Open((STRPTR)to, MODE_NEWFILE))) {
        ok = Write(fh, b, strlen(b)) == (LONG)strlen(b);
        if (!Close(fh))
            ok = FALSE;
    }
    FreeVec(b);
    return ok;
}

/* run a command, quietly; its return code */
static LONG run(const char *cmd)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)"NIL:", MODE_NEWFILE);
    LONG rc = SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, NP_StackSize, 16384, TAG_DONE);
    if (rc == -1) {
        if (in) Close(in);
        if (out) Close(out);
    } else {
        Close(in);
        Close(out);
    }
    return rc;
}

/* ------------------------------------------------------------------ */
/* the files                                                           */

/* key=value of a NetInterfaces file line; FALSE for comments */
static BOOL keyval(char *line, char **k, char **v)
{
    char *eq;
    trim(line);
    if (!*line || *line == '#' || *line == ';' || !(eq = strchr(line, '=')))
        return FALSE;
    *eq = 0;
    *k = line;
    *v = eq + 1;
    trim(*k);
    trim(*v);
    return TRUE;
}

static void read_iface(Iface *f)
{
    char *b = slurp(f->file), *l, *k, *v, *next;
    BOOL addr = FALSE, conf = FALSE;
    f->mode = MODE_MANUAL;
    f->unit = 0;
    if (!b)
        return;
    for (l = b; l && *l; l = next) {
        char line[LINE];
        int n;
        next = strchr(l, '\n');
        n = next ? next - l : (int)strlen(l);
        if (next)
            next++;
        if (n >= LINE)
            n = LINE - 1;
        memcpy(line, l, n);
        line[n] = 0;
        if (!strncmp(line, HEADER, strlen(HEADER)))
            f->ours = TRUE;
        if (!keyval(line, &k, &v))
            continue;
        if (!Stricmp((STRPTR)k, (STRPTR)"device"))
            strncpy(f->device, v, sizeof(f->device) - 1);
        else if (!Stricmp((STRPTR)k, (STRPTR)"unit"))
            f->unit = atol(v);
        else if (!Stricmp((STRPTR)k, (STRPTR)"address")) {
            if (Stricmp((STRPTR)v, (STRPTR)"dynamic"))
                strncpy(f->addr, v, sizeof(f->addr) - 1);
            else
                f->mode = MODE_DHCP;
            addr = TRUE;
        } else if (!Stricmp((STRPTR)k, (STRPTR)"netmask"))
            strncpy(f->mask, v, sizeof(f->mask) - 1);
        else if (!Stricmp((STRPTR)k, (STRPTR)"gateway") && ip_ok(v, FALSE))
            strncpy(f->gw, v, sizeof(f->gw) - 1);
        else if (!Stricmp((STRPTR)k, (STRPTR)"nameserver") && ip_ok(v, FALSE))
            strncpy(f->dns[f->dns[0][0] != 0], v, sizeof(f->dns[0]) - 1);
        else if (!Stricmp((STRPTR)k, (STRPTR)"configure")) {
            conf = TRUE;
            if (!Stricmp((STRPTR)v, (STRPTR)"dhcp"))
                f->mode = MODE_DHCP;
            else if (!Strnicmp((STRPTR)v, (STRPTR)"auto", 4) || !Stricmp((STRPTR)v, (STRPTR)"fastauto") ||
                     !Stricmp((STRPTR)v, (STRPTR)"slowauto"))
                f->mode = MODE_AUTO;
        }
    }
    if (!addr && !conf)
        f->mode = MODE_PEER;            /* PPP: no address in the file */
    f->filemode = f->mode;
    FreeVec(b);
}

static int cmp_iface(const void *a, const void *b)
{
    return Stricmp((STRPTR)((Iface *)a)->name, (STRPTR)((Iface *)b)->name);
}

static BOOL is_live(const char *name);

static void scan_dir(const char *dir, BOOL atboot)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)dir, SHARED_LOCK);
    if (l && fib && Examine(l, fib))
        while (ExNext(l, fib) && nifs < MAXIF) {
            char *n = (char *)fib->fib_FileName;
            int len = strlen(n);
            Iface *f;
            int i;
            if (fib->fib_DirEntryType > 0 || (len > 5 && !Stricmp((STRPTR)(n + len - 5), (STRPTR)".info")) ||
                len >= (int)sizeof(ifs[0].name) || (len > 4 && !Stricmp((STRPTR)(n + len - 4), (STRPTR)".old")))
                continue;
            /* in both: the one started at boot counts */
            for (i = 0; i < nifs && Stricmp((STRPTR)ifs[i].name, (STRPTR)n); i++)
                ;
            if (i < nifs)
                continue;
            f = &ifs[nifs++];
            memset(f, 0, sizeof(*f));
            strcpy(f->name, n);
            snprintf(f->file, sizeof(f->file), "%s/%s", dir, n);
            f->atboot = atboot;
            read_iface(f);
            /* the Storage drawer holds Roadshow's examples for every card
             * there is: only what the user set up shows */
            if (!atboot && !f->ours && Strnicmp((STRPTR)n, (STRPTR)"Net", 3) && !is_live(n))
                nifs--;
        }
    if (l)
        UnLock(l);
    if (fib)
        FreeDosObject(DOS_FIB, fib);
}

static void read_globals(void)
{
    char *b, *l, *next;
    gateway[0] = dns1[0] = dns2[0] = 0;
    if ((b = slurp(ROUTES))) {
        for (l = b; l && *l; l = next) {
            char line[LINE], *p;
            int n;
            next = strchr(l, '\n');
            n = next ? next - l : (int)strlen(l);
            if (next)
                next++;
            if (n >= LINE)
                n = LINE - 1;
            memcpy(line, l, n);
            line[n] = 0;
            trim(line);
            if (*line == '#' || *line == ';')
                continue;
            /* "DEFAULT=1.2.3.4", "DEFAULT 1.2.3.4" or "default 1.2.3.4" */
            if (!Strnicmp((STRPTR)line, (STRPTR)"DEFAULT", 7) || !Strnicmp((STRPTR)line, (STRPTR)"DEFAULTGATEWAY", 14)) {
                p = line + (Strnicmp((STRPTR)line, (STRPTR)"DEFAULTGATEWAY", 14) ? 7 : 14);
                while (*p == ' ' || *p == '=' || *p == '\t')
                    p++;
                if (ip_ok(p, FALSE))
                    strncpy(gateway, p, sizeof(gateway) - 1);
            }
        }
        FreeVec(b);
    }
    if ((b = slurp(RESOLV))) {
        for (l = b; l && *l; l = next) {
            char line[LINE], *p;
            int n;
            next = strchr(l, '\n');
            n = next ? next - l : (int)strlen(l);
            if (next)
                next++;
            if (n >= LINE)
                n = LINE - 1;
            memcpy(line, l, n);
            line[n] = 0;
            trim(line);
            if (Strnicmp((STRPTR)line, (STRPTR)"nameserver", 10))
                continue;
            p = line + 10;
            trim(p);
            if (!ip_ok(p, FALSE))
                continue;
            if (!dns1[0])
                strncpy(dns1, p, sizeof(dns1) - 1);
            else if (!dns2[0])
                strncpy(dns2, p, sizeof(dns2) - 1);
        }
        FreeVec(b);
    }
}

/* Wi-Fi: the first network={...} of Wireless.prefs */
static void read_wireless(void)
{
    char *b = slurp("ENVARC:" WPREFS), *p, *q;
    ssid[0] = psk[0] = 0;
    if (!b)
        b = slurp("ENV:" WPREFS);
    if (!b)
        return;
    if ((p = strstr(b, "ssid=\"")) && (q = strchr(p + 6, '"')) && q - (p + 6) < (int)sizeof(ssid)) {
        memcpy(ssid, p + 6, q - (p + 6));
        ssid[q - (p + 6)] = 0;
    }
    if ((p = strstr(b, "psk=\"")) && (q = strchr(p + 5, '"')) && q - (p + 5) < (int)sizeof(psk)) {
        memcpy(psk, p + 5, q - (p + 5));
        psk[q - (p + 5)] = 0;
    }
    trim(ssid);
    trim(psk);
    strcpy(ssid0, ssid);
    strcpy(psk0, psk);
    FreeVec(b);
}

/* SANA-II drivers in DEVS:Networks, for the Device chooser */
static void read_devices(void)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)"DEVS:Networks", SHARED_LOCK);
    int i, j;
    ndevs = 0;
    if (l && fib && Examine(l, fib))
        while (ExNext(l, fib) && ndevs < MAXDEV) {
            char *n = (char *)fib->fib_FileName;
            int len = strlen(n);
            if (fib->fib_DirEntryType < 0 && len > 7 && len < 40 && !Stricmp((STRPTR)(n + len - 7), (STRPTR)".device"))
                strcpy(devnames[ndevs++], n);
        }
    if (l)
        UnLock(l);
    if (fib)
        FreeDosObject(DOS_FIB, fib);
    for (i = 1; i < ndevs; i++)
        for (j = i; j > 0 && Stricmp((STRPTR)devnames[j - 1], (STRPTR)devnames[j]) > 0; j--) {
            char t[40];
            strcpy(t, devnames[j]);
            strcpy(devnames[j], devnames[j - 1]);
            strcpy(devnames[j - 1], t);
        }
}

/* ------------------------------------------------------------------ */
/* writing                                                             */

/* the file again: our old header and the lines of keys go, everything
 * else stays; then the header and add at the end */
static BOOL rewrite(const char *path, const char *const *keys, BOOL (*is_key)(const char *, const char *const *),
                    const char *add, const char *header)
{
    char *b = slurp(path), *l, *next, *o, *p;
    BPTR fh;
    LONG len;
    BOOL ok;
    /* there but not readable: its other lines would be lost */
    if (!b && exists(path))
        return FALSE;
    if (!(o = AllocVec((b ? strlen(b) : 0) + strlen(header) + strlen(add) + 8, MEMF_ANY))) {
        if (b) FreeVec(b);
        return FALSE;
    }
    p = o;
    for (l = b; l && *l; l = next) {
        char line[LINE];
        int n, m;
        next = strchr(l, '\n');
        n = next ? next - l + 1 : (int)strlen(l);
        next = l + n;
        m = n >= LINE ? LINE - 1 : n;
        memcpy(line, l, m);
        line[m] = 0;
        trim(line);
        if (!strcmp(line, header) || is_key(line, keys))
            continue;
        memcpy(p, l, n);
        p += n;
        if (l[n - 1] != '\n')
            *p++ = '\n';
    }
    /* (amiga.lib's sprintf returns no length) */
    strcpy(p, header);
    strcat(p, "\n");
    strcat(p, add);
    len = p - o + strlen(p);
    ok = FALSE;
    if ((fh = Open((STRPTR)path, MODE_NEWFILE))) {
        ok = Write(fh, o, len) == len;
        if (!Close(fh))
            ok = FALSE;
        /* a full disk: the file as it was (a second file beside it would
         * be one more interface at boot) */
        if (!ok && b && (fh = Open((STRPTR)path, MODE_NEWFILE))) {
            Write(fh, b, strlen(b));
            Close(fh);
        }
    }
    FreeVec(o);
    if (b) FreeVec(b);
    return ok;
}

static BOOL copy_icon(const char *from, const char *to)
{
    BPTR in = Open((STRPTR)from, MODE_OLDFILE), out;
    UBYTE buf[512];
    LONG n;
    BOOL ok = TRUE;
    if (!in)
        return FALSE;
    if (!(out = Open((STRPTR)to, MODE_NEWFILE))) {
        Close(in);
        return FALSE;
    }
    while ((n = Read(in, buf, sizeof(buf))) > 0)
        if (Write(out, buf, n) != n)
            ok = FALSE;
    Close(in);
    Close(out);
    return ok && n == 0;
}

static BOOL key_line(const char *line, const char *const *keys)
{
    char buf[LINE], *k, *v;
    int i;
    strncpy(buf, line, LINE - 1);
    buf[LINE - 1] = 0;
    if (!keyval(buf, &k, &v))
        return FALSE;
    for (i = 0; keys[i]; i++)
        if (!Stricmp((STRPTR)k, (STRPTR)keys[i]))
            return TRUE;
    return FALSE;
}

static BOOL word_line(const char *line, const char *const *keys)
{
    int i;
    if (*line == '#' || *line == ';')
        return FALSE;
    for (i = 0; keys[i]; i++)
        if (!Strnicmp((STRPTR)line, (STRPTR)keys[i], strlen(keys[i])))
            return TRUE;
    return FALSE;
}

static BOOL own_keys(void);             /* AmiTCP_NG: see below */

static BOOL save_iface(Iface *f, char *err, ULONG elen)
{
    static const char *const keys[] = { "device", "unit", "address", "netmask", "configure", "gateway", "nameserver", NULL };
    char add[500], path[160], old[160], dir[64];
    const char *want = f->atboot ? IFDIR : OFFDIR;

    ensure_dir("ENVARC:ZorroNet");
    if (f->file[0]) {
        /* the file as it was before ZorroNet first changed it */
        snprintf(old, sizeof(old), "ENVARC:ZorroNet/%s.old", f->name);
        if (!exists(old))
            copy_file(f->file, old);
    }
    snprintf(path, sizeof(path), "%s/%s", want, f->name);
    /* a file of this name in that drawer already (an example of the
     * stack): a copy of it first */
    if (Stricmp((STRPTR)f->file, (STRPTR)path) && exists(path)) {
        snprintf(old, sizeof(old), "ENVARC:ZorroNet/%s.replaced", f->name);
        if (!exists(old) && !copy_file(path, old)) {
            snprintf(err, elen, "%s is there already, and a copy\nof it could not be made.", path);
            return FALSE;
        }
    }
    /* started at boot or not: the file changes drawer, with its icon */
    if (f->file[0] && Stricmp((STRPTR)f->file, (STRPTR)path)) {
        if (!f->atboot)
            ensure_dir("SYS:Storage");      /* not every system has it */
        ensure_dir(want);
        if (!Rename((STRPTR)f->file, (STRPTR)path)) {
            /* another volume or a name taken: copy, then delete */
            if (!copy_file(f->file, path)) {
                snprintf(err, elen, "%s could not be written.", path);
                return FALSE;
            }
            if (!DeleteFile((STRPTR)f->file)) {
                snprintf(err, elen, "%s could not be deleted.\nIs it protected?", f->file);
                return FALSE;
            }
        }
        {
            char a[170], b[170];
            snprintf(a, sizeof(a), "%s.info", f->file);
            snprintf(b, sizeof(b), "%s.info", path);
            if (exists(a))
                Rename((STRPTR)a, (STRPTR)b);
        }
    }
    if (!f->file[0]) {
        if (!f->atboot)
            ensure_dir("SYS:Storage");
        ensure_dir(want);
    }
    strcpy(f->file, path);
    strcpy(dir, want);
    (void)dir;
    switch (f->mode) {
    case MODE_DHCP:
        snprintf(add, sizeof(add), "device=%s\nunit=%ld\nconfigure=dhcp\n", f->device, (long)f->unit);
        break;
    case MODE_AUTO:
        snprintf(add, sizeof(add), "device=%s\nunit=%ld\nconfigure=%s\n", f->device, (long)f->unit,
                 f->wireless ? "fastauto" : "auto");
        break;
    case MODE_PEER:
        snprintf(add, sizeof(add), "device=%s\nunit=%ld\n", f->device, (long)f->unit);
        break;
    default:
        snprintf(add, sizeof(add), "device=%s\nunit=%ld\naddress=%s\nnetmask=%s\n", f->device, (long)f->unit,
                 f->addr, f->mask);
    }
    /* AmiTCP_NG reads the gateway and the DNS servers only from here, the
     * others from DEVS:Internet, where save_globals puts them as well */
    if (own_keys()) {
        ULONG n = strlen(add);
        if (f->mode == MODE_MANUAL && gateway[0])
            n += snprintf(add + n, sizeof(add) - n, "gateway=%s\n", gateway);
        if (dns1[0])
            n += snprintf(add + n, sizeof(add) - n, "nameserver=%s\n", dns1);
        if (dns2[0])
            snprintf(add + n, sizeof(add) - n, "nameserver=%s\n", dns2);
        strcpy(f->gw, f->mode == MODE_MANUAL ? gateway : "");
        strcpy(f->dns[0], dns1);
        strcpy(f->dns[1], dns2);
    }
    if (!rewrite(path, keys, key_line, add, HEADER)) {
        snprintf(err, elen, "%s could not be written.\nIs the disk write protected?", path);
        return FALSE;
    }
    f->filemode = f->mode;
    /* an icon like the others in the drawer */
    {
        char icon[170];
        snprintf(icon, sizeof(icon), "%s.info", path);
        if (!exists(icon)) {
            int i;
            for (i = 0; i < nifs; i++) {
                char from[170];
                snprintf(from, sizeof(from), "%s.info", ifs[i].file);
                if (&ifs[i] != f && ifs[i].file[0] && exists(from) && copy_icon(from, icon))
                    break;
            }
        }
    }
    return TRUE;
}

/* manual: the gateway is written; keep: the routes file stays as it is
 * (another interface set by hand uses it) */
static BOOL save_globals(BOOL manual, BOOL keep, char *err, ULONG elen)
{
    static const char *const rkeys[] = { "DEFAULT", NULL };
    static const char *const nkeys[] = { "nameserver", NULL };
    char add[100];
    add[0] = 0;
    /* with DHCP the server gives the gateway: a fixed one would win */
    if (manual && gateway[0])
        snprintf(add, sizeof(add), "DEFAULT=%s\n", gateway);
    if (!keep && (exists(ROUTES) || add[0]))
        if (!rewrite(ROUTES, rkeys, word_line, add, HEADER)) {
            snprintf(err, elen, "%s could not be written.", ROUTES);
            return FALSE;
        }
    add[0] = 0;
    if (dns1[0])
        snprintf(add, sizeof(add), "nameserver %s\n", dns1);
    if (dns2[0])
        snprintf(add + strlen(add), sizeof(add) - strlen(add), "nameserver %s\n", dns2);
    if (!rewrite(RESOLV, nkeys, word_line, add, HEADER)) {
        snprintf(err, elen, "%s could not be written.", RESOLV);
        return FALSE;
    }
    return TRUE;
}

static void quote_into(char *out, ULONG len, const char *s)
{
    /* wpa_supplicant strings: no quotes or line ends inside */
    ULONG o = 0;
    for (; *s && o < len - 1; s++)
        if (*s != '"' && *s != '\n' && *s != '\r')
            out[o++] = *s;
    out[o] = 0;
}

static BOOL save_wireless(char *err, ULONG elen)
{
    char s[40], k[72], text[300];
    BPTR fh;
    int i;
    quote_into(s, sizeof(s), ssid);
    quote_into(k, sizeof(k), psk);
    /* not touched here: the file may have more than this window shows
     * (other networks, a password as a key) */
    if (!s[0] || (!strcmp(ssid, ssid0) && !strcmp(psk, psk0)))
        return TRUE;
    if (strchr(ssid, '"') || strchr(psk, '"')) {
        snprintf(err, elen, "The name and the password of a Wi-Fi network\ncannot have a \" in them here.");
        return FALSE;
    }
    if (k[0] && (strlen(k) < 8 || strlen(k) > 63)) {
        snprintf(err, elen, "A WPA password has 8 to 63 characters.");
        return FALSE;
    }
    if (k[0])
        snprintf(text, sizeof(text), "# set by ZorroNet\nnetwork={\n\tssid=\"%s\"\n\tkey_mgmt=WPA-PSK\n\tpsk=\"%s\"\n}\n", s, k);
    else
        snprintf(text, sizeof(text), "# set by ZorroNet\nnetwork={\n\tssid=\"%s\"\n\tkey_mgmt=NONE\n}\n", s);
    {
        /* networks somebody else wrote there are kept in a copy */
        char *b = slurp("ENVARC:" WPREFS);
        BOOL other = b && strncmp(b, "# set by ZorroNet", 17) != 0;
        if (b)
            FreeVec(b);
        if (other) {
            ensure_dir("ENVARC:ZorroNet");
            if (!copy_file("ENVARC:" WPREFS, "ENVARC:ZorroNet/Wireless.prefs.old")) {
                snprintf(err, elen, "The old wireless settings could not be kept in\nENVARC:ZorroNet: nothing was changed.");
                return FALSE;
            }
        }
    }
    for (i = 0; i < 2; i++) {
        BOOL ok;
        const char *where = i ? "ENV:" WPREFS : "ENVARC:" WPREFS;
        ensure_dir(i ? "ENV:Sys" : "ENVARC:Sys");
        if (!(fh = Open((STRPTR)where, MODE_NEWFILE))) {
            snprintf(err, elen, "%s could not be written.", where);
            return FALSE;
        }
        ok = Write(fh, text, strlen(text)) == (LONG)strlen(text);
        if (!Close(fh) || !ok) {
            snprintf(err, elen, "%s could not be written.", where);
            return FALSE;
        }
    }
    strcpy(ssid0, ssid);
    strcpy(psk0, psk);
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* what the interfaces do now                                         */

/* the stack in use; asked again until there is one */
static TcpStack stack;

static void find_stack(void)
{
    if (!SocketBase)
        SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 3);
    if (stack.kind == TS_NONE)
        stack_ident(SocketBase, &stack);
}

/* one that takes Roadshow's calls, commands and files */
static BOOL can_set(void)
{
    find_stack();
    return stack.api;
}

static BOOL own_keys(void)
{
    find_stack();
    return stack.kind == TS_AMITCP_NG;
}

/* one with settings of its own (Miami, Genesis, AmiTCP ...) */
static BOOL foreign(void)
{
    find_stack();
    return stack.kind != TS_NONE && !stack.api;
}

static void ip_text(ULONG ip, char *out, ULONG len)
{
    snprintf(out, len, "%lu.%lu.%lu.%lu", (unsigned long)(ip >> 24), (unsigned long)((ip >> 16) & 255),
             (unsigned long)((ip >> 8) & 255), (unsigned long)(ip & 255));
}

/* 10000000 -> "10 Mbit/s" */
static void fmt_bits(char *b, ULONG len, ULONG bps)
{
    if (bps >= 10000000)
        snprintf(b, len, "%lu Mbit/s", (unsigned long)((bps + 500000) / 1000000));
    else if (bps >= 1000000)
        snprintf(b, len, "%lu.%lu Mbit/s", (unsigned long)(bps / 1000000), (unsigned long)(bps / 100000 % 10));
    else
        snprintf(b, len, "%lu kbit/s", (unsigned long)(bps / 1000));
}

/* ", 10 Mbit/s" for the line at the bottom, or nothing */
static const char *link_speed(Iface *f)
{
    static char b[32];
    b[0] = 0;
    if (f->live && f->state == SM_Up && f->bps) {
        strcpy(b, ", ");
        fmt_bits(b + 2, sizeof(b) - 2, f->bps);
    }
    return b;
}

static void read_foreign(void);

/* does the stack run an interface of this name? */
static BOOL is_live(const char *name)
{
    struct List *l;
    struct Node *n;
    BOOL yes = FALSE;
    if (!can_set() || !(l = ObtainInterfaceList()))
        return FALSE;
    for (n = l->lh_Head; n->ln_Succ && !yes; n = n->ln_Succ)
        yes = n->ln_Name && !Stricmp((STRPTR)n->ln_Name, (STRPTR)name);
    ReleaseInterfaceList(l);
    return yes;
}

static void read_live(void)
{
    struct List *l;
    struct Node *n;
    int i;
    if (foreign()) {
        read_foreign();
        return;
    }
    for (i = 0; i < nifs; i++) {
        ifs[i].live = FALSE;
        strcpy(ifs[i].now, ifs[i].file[0] ? "not running" : "new, not saved");
    }
    if (!can_set() || !(l = ObtainInterfaceList()))
        return;
    for (n = l->lh_Head; n->ln_Succ; n = n->ln_Succ) {
        struct sockaddr_in a, m;
        LONG state = SM_Down, bind = IFABT_Unknown, unit = 0, bps = 0;
        STRPTR dev = NULL;
        char as[16], ms[16];
        if (!n->ln_Name)
            continue;
        /* one given another name still runs under the old one */
        for (i = 0; i < nifs && Stricmp((STRPTR)ifs[i].livename, (STRPTR)n->ln_Name); i++)
            ;
        if (i == nifs)
            for (i = 0; i < nifs && Stricmp((STRPTR)ifs[i].name, (STRPTR)n->ln_Name); i++)
                ;
        if (i == nifs)
            continue;
        memset(&a, 0, sizeof(a));
        memset(&m, 0, sizeof(m));
        if (QueryInterfaceTags((STRPTR)n->ln_Name, IFQ_State, (ULONG)&state, IFQ_Address, (ULONG)&a,
                               IFQ_NetMask, (ULONG)&m, IFQ_AddressBindType, (ULONG)&bind,
                               IFQ_DeviceName, (ULONG)&dev, IFQ_DeviceUnit, (ULONG)&unit, IFQ_BPS, (ULONG)&bps, TAG_DONE) != 0)
            continue;
        ifs[i].live = TRUE;
        strncpy(ifs[i].livename, n->ln_Name, sizeof(ifs[i].livename) - 1);
        ifs[i].livedev[0] = 0;
        if (dev)
            strncpy(ifs[i].livedev, (char *)dev, sizeof(ifs[i].livedev) - 1);
        ifs[i].liveunit = unit;
        ifs[i].bps = bps;
        ifs[i].liveaddr[0] = 0;
        if (a.sin_addr.s_addr)
            ip_text(a.sin_addr.s_addr, ifs[i].liveaddr, sizeof(ifs[i].liveaddr));
        ip_text(m.sin_addr.s_addr, ifs[i].livemask, sizeof(ifs[i].livemask));
        /* AmiTCP_NG does not say how it got the address, and AmiNetXDuo
         * still says "dynamic" after it was set by hand: the file knows */
        ifs[i].dynamic = stack.kind == TS_ROADSHOW ? bind == IFABT_Dynamic : ifs[i].filemode == MODE_DHCP;
        ifs[i].state = state;
        ip_text(a.sin_addr.s_addr, as, sizeof(as));
        ip_text(m.sin_addr.s_addr, ms, sizeof(ms));
        if (state != SM_Up)
            snprintf(ifs[i].now, sizeof(ifs[i].now), "%s", state == SM_Offline ? "offline" : "down");
        else if (!a.sin_addr.s_addr)
            strcpy(ifs[i].now, "up, waiting for an address");
        else
            snprintf(ifs[i].now, sizeof(ifs[i].now), "up, %s%s", as, ifs[i].dynamic ? " (DHCP)" : "");
    }
    ReleaseInterfaceList(l);
}

/* any other stack: its interfaces and addresses, only to look at */
static void read_foreign(void)
{
    static char buf[2048];
    struct ifconf ic;
    LONG s = socket(AF_INET, SOCK_DGRAM, 0);
    char *p, *e;
    nifs = 0;
    if (s < 0)
        return;
    memset(&ic, 0, sizeof(ic));
    memset(buf, 0, sizeof(buf));
    ic.ifc_len = sizeof(buf);
    ic.ifc_buf = buf;
    if (IoctlSocket(s, SIOCGIFCONF, (APTR)&ic) == 0 && ic.ifc_len > 0 && ic.ifc_len <= (int)sizeof(buf))
        for (p = buf, e = buf + ic.ifc_len; p + sizeof(struct ifreq) <= e && nifs < MAXIF;) {
            struct ifreq *r = (struct ifreq *)p, q;
            struct sockaddr_in *a = (struct sockaddr_in *)&r->ifr_addr;
            int step = IFNAMSIZ + (r->ifr_addr.sa_len > sizeof(struct sockaddr) ? r->ifr_addr.sa_len
                                                                              : sizeof(struct sockaddr));
            p += step;
            if (r->ifr_addr.sa_family != AF_INET || !r->ifr_name[0] || !strncmp(r->ifr_name, "lo", 2) ||
                !a->sin_addr.s_addr)
                continue;
            {
                Iface *f = &ifs[nifs++];
                memset(f, 0, sizeof(*f));
                strncpy(f->name, r->ifr_name, sizeof(f->name) - 1 < IFNAMSIZ ? sizeof(f->name) - 1 : IFNAMSIZ);
                ip_text(a->sin_addr.s_addr, f->liveaddr, sizeof(f->liveaddr));
                f->live = TRUE;
                f->state = SM_Up;
                f->mode = MODE_PEER;
                memset(&q, 0, sizeof(q));
                memcpy(q.ifr_name, r->ifr_name, IFNAMSIZ);
                if (IoctlSocket(s, SIOCGIFFLAGS, (APTR)&q) == 0 && !(q.ifr_flags & IFF_UP))
                    f->state = SM_Down;
                memset(&q, 0, sizeof(q));
                memcpy(q.ifr_name, r->ifr_name, IFNAMSIZ);
                if (IoctlSocket(s, SIOCGIFNETMASK, (APTR)&q) == 0)
                    ip_text(((struct sockaddr_in *)&q.ifr_addr)->sin_addr.s_addr, f->livemask, sizeof(f->livemask));
                snprintf(f->now, sizeof(f->now), "%s, %s", f->state == SM_Up ? "up" : "down", f->liveaddr);
            }
        }
    if (!nifs) {
        /* it does not tell: the address a connection would go out with
         * (nothing is sent by this) */
        struct sockaddr_in a;
        socklen_t al = sizeof(a);
        memset(&a, 0, sizeof(a));
        a.sin_len = sizeof(a);
        a.sin_family = AF_INET;
        a.sin_port = htons(53);
        a.sin_addr.s_addr = 0x01010101;
        if (connect(s, (struct sockaddr *)&a, sizeof(a)) == 0 && getsockname(s, (struct sockaddr *)&a, &al) == 0 &&
            a.sin_addr.s_addr && (ntohl(a.sin_addr.s_addr) >> 24) != 127) {
            Iface *f = &ifs[nifs++];
            memset(f, 0, sizeof(*f));
            strcpy(f->name, "network");
            ip_text(a.sin_addr.s_addr, f->liveaddr, sizeof(f->liveaddr));
            f->live = TRUE;
            f->state = SM_Up;
            f->mode = MODE_PEER;
            snprintf(f->now, sizeof(f->now), "up, %s", f->liveaddr);
        }
    }
    CloseSocket(s);
}

/* the default gateway in use, from ShowNetStatus ("" if none) */
static char leasegw[16];         /* AmiNetXDuo: the router the DHCP server named */

/* the address after p, "" if there is none */
static void ip_at(const char *p, char *out)
{
    char a[16];
    int n = 0;
    while (*p == ' ')
        p++;
    while (n < 15 && ((*p >= '0' && *p <= '9') || *p == '.'))
        a[n++] = *p++;
    a[n] = 0;
    if (ip_ok(a, FALSE))
        strcpy(out, a);
}

static void read_livegw(void)
{
    char *b, *p;
    livegw[0] = leasegw[0] = 0;
    if (!can_set() || run("ShowNetStatus >T:ZorroNet.tmp") != 0)
        return;
    if ((b = slurp("T:ZorroNet.tmp"))) {
        /* "Default gateway address = 1.2.3.4"; AmiNetXDuo: "Default route:  1.2.3.4"
         * and "offered     router      1.2.3.4" */
        if (((p = strstr(b, "Default gateway address")) && (p = strchr(p, '='))) ||
            ((p = strstr(b, "Default route:")) && (p = strchr(p, ':'))))
            ip_at(p + 1, livegw);
        if (stack.kind == TS_NETXDUO && (p = strstr(b, "offered ")) && (p = strstr(p, "router ")))
            ip_at(p + 7, leasegw);
        FreeVec(b);
    }
    DeleteFile((STRPTR)"T:ZorroNet.tmp");
}

/* the DNS servers set by hand become dns1/dns2; the ones from DHCP stay */
static void sync_dns(void)
{
    struct List *l;
    struct Node *n;
    char gone[3][16];
    int ng = 0, i;
    BOOL have1 = !dns1[0], have2 = !dns2[0];
    if (!can_set() || !(l = ObtainDomainNameServerList()))
        return;
    for (n = l->lh_Head; n->ln_Succ; n = n->ln_Succ) {
        struct DomainNameServerNode *d = (struct DomainNameServerNode *)n;
        char *a = (char *)d->dnsn_Address;
        if (!a)
            continue;
        if (!strcmp(a, dns1))
            have1 = TRUE;
        else if (!strcmp(a, dns2))
            have2 = TRUE;
        else if (d->dnsn_UseCount < 0 && ng < 3)
            strncpy(gone[ng], a, 15), gone[ng++][15] = 0;
    }
    ReleaseDomainNameServerList(l);
    for (i = 0; i < ng; i++)
        RemoveDomainNameServer((STRPTR)gone[i]);
    if (!have1)
        AddDomainNameServer((STRPTR)dns1);
    if (!have2)
        AddDomainNameServer((STRPTR)dns2);
}

/* ------------------------------------------------------------------ */
/* Wi-Fi                                                               */

static ULONG no_copy(register APTR to __asm("a0"), register APTR from __asm("a1"), register ULONG n __asm("d0"))
{
    (void)to; (void)from; (void)n;
    return FALSE;
}

static struct TagItem bufftags[] = {
    { S2_CopyToBuff, (ULONG)no_copy }, { S2_CopyFromBuff, (ULONG)no_copy }, { TAG_DONE, 0 }
};

/* open the interface's device; also says whether it is a wireless one */
static struct IOSana2Req *open_dev(Iface *f, struct MsgPort **mp)
{
    struct IOSana2Req *io;
    if (!f->device[0] || !(*mp = CreateMsgPort()))
        return NULL;
    if (!(io = (struct IOSana2Req *)CreateIORequest(*mp, sizeof(struct IOSana2Req)))) {
        DeleteMsgPort(*mp);
        return NULL;
    }
    io->ios2_BufferManagement = bufftags;
    if (OpenDevice((STRPTR)f->device, f->unit, (struct IORequest *)io, 0) != 0) {
        DeleteIORequest((struct IORequest *)io);
        DeleteMsgPort(*mp);
        return NULL;
    }
    return io;
}

static void close_dev(struct IOSana2Req *io, struct MsgPort *mp)
{
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(mp);
}

static BOOL has_cmd(struct IOSana2Req *io, UWORD cmd)
{
    struct NSDeviceQueryResult q;
    struct IOStdReq *sio = (struct IOStdReq *)io;
    UWORD *c;
    memset(&q, 0, sizeof(q));
    sio->io_Command = NSCMD_DEVICEQUERY;
    sio->io_Data = &q;
    sio->io_Length = sizeof(q);
    if (DoIO((struct IORequest *)io) != 0 || !q.nsdqr_SupportedCommands)
        return FALSE;
    for (c = (UWORD *)q.nsdqr_SupportedCommands; *c; c++)
        if (*c == cmd)
            return TRUE;
    return FALSE;
}

static void check_wireless(Iface *f)
{
    struct MsgPort *mp;
    struct IOSana2Req *io;
    if (f->wchecked)
        return;
    f->wchecked = TRUE;
    if ((io = open_dev(f, &mp))) {
        f->wireless = has_cmd(io, S2_GETSIGNALQUALITY) || has_cmd(io, S2_GETNETWORKS);
        close_dev(io, mp);
    }
}

/* the networks in reach, the strongest first; -1: the device cannot scan */
static int scan(Iface *f)
{
    struct MsgPort *mp;
    struct IOSana2Req *io;
    APTR pool;
    int i, j;
    nnets = 0;
    if (!(io = open_dev(f, &mp)))
        return -1;
    if (!has_cmd(io, S2_GETNETWORKS) || !(pool = CreatePool(MEMF_ANY, 4096, 1024))) {
        close_dev(io, mp);
        return -1;
    }
    io->ios2_Req.io_Command = S2_GETNETWORKS;
    io->ios2_Data = pool;
    io->ios2_StatData = NULL;           /* no SSID: all networks */
    io->ios2_DataLength = 0;
    SendIO((struct IORequest *)io);
    for (i = 0; i < 150 && !CheckIO((struct IORequest *)io); i++)
        Delay(5);                       /* up to 15 seconds */
    if (!CheckIO((struct IORequest *)io))
        AbortIO((struct IORequest *)io);
    WaitIO((struct IORequest *)io);
    if (io->ios2_Req.io_Error == 0 && io->ios2_StatData) {
        struct TagItem **list = (struct TagItem **)io->ios2_StatData;
        for (i = 0; i < (int)io->ios2_DataLength && nnets < MAXNET; i++) {
            struct TagItem *t;
            Net *n = &nets[nnets];
            UBYTE *s;
            memset(n, 0, sizeof(*n));
            if (!list[i] || !(t = FindTagItem(S2INFO_SSID, list[i])) || !(s = (UBYTE *)t->ti_Data) || !*s)
                continue;               /* hidden networks have no name */
            strncpy(n->ssid, (char *)s, sizeof(n->ssid) - 1);
            for (j = 0; j < nnets && strcmp(nets[j].ssid, n->ssid); j++)
                ;
            n->signal = (t = FindTagItem(S2INFO_Signal, list[i])) ? (LONG)t->ti_Data : -100;
            if (FindTagItem(S2INFO_WPAInfo, list[i]))
                n->enc = 2;
            else if ((t = FindTagItem(S2INFO_Encryption, list[i])) && t->ti_Data != S2ENC_NONE)
                n->enc = t->ti_Data == S2ENC_WEP ? 1 : 2;
            if (j < nnets) {            /* one name, several access points */
                if (n->signal > nets[j].signal)
                    nets[j].signal = n->signal;
                continue;
            }
            nnets++;
        }
    }
    DeletePool(pool);
    close_dev(io, mp);
    for (i = 1; i < nnets; i++)
        for (j = i; j > 0 && nets[j].signal > nets[j - 1].signal; j--) {
            Net t = nets[j];
            nets[j] = nets[j - 1];
            nets[j - 1] = t;
        }
    for (i = 0; i < nnets; i++) {
        strcpy(nets[i].row[0], nets[i].ssid);
        snprintf(nets[i].row[1], sizeof(nets[i].row[1]), "%ld dBm", (long)nets[i].signal);
        strcpy(nets[i].row[2], nets[i].enc == 2 ? "WPA" : nets[i].enc == 1 ? "WEP" : "open");
    }
    return nnets;
}

/* WirelessManager has to run before the interface is added: a line in
 * S:Network-Startup, before AddNetInterface */
#define WM_TAG "; ZorroNet: Wi-Fi"

static BOOL startup_has_wm(void)
{
    char *b = slurp("S:Network-Startup");
    BOOL has = b && strstr(b, "WirelessManager") != NULL;
    if (b)
        FreeVec(b);
    return has;
}

static BOOL startup_add_wm(Iface *f, char *err, ULONG elen)
{
    char *b = slurp("S:Network-Startup"), *at;
    char line[160];
    BPTR fh;
    BOOL ok;
    LONG l, n;
    if (!b) {
        snprintf(err, elen, "S:Network-Startup was not found.");
        return FALSE;
    }
    if (!exists("ENVARC:ZorroNet/Network-Startup.old"))
        copy_file("S:Network-Startup", "ENVARC:ZorroNet/Network-Startup.old");
    snprintf(line, sizeof(line), "%s\nRun <>NIL: C:WirelessManager DEVICE=%s UNIT=%ld\n", WM_TAG, f->device, (long)f->unit);
    at = strstr(b, "AddNetInterface");
    while (at && at > b && at[-1] != '\n')
        at--;
    if (!(fh = Open((STRPTR)"S:Network-Startup", MODE_NEWFILE))) {
        FreeVec(b);
        snprintf(err, elen, "S:Network-Startup could not be written.");
        return FALSE;
    }
    if (!at)
        at = b + strlen(b);
    n = at - b;
    l = strlen(line);
    ok = Write(fh, b, n) == n && Write(fh, line, l) == l && Write(fh, at, strlen(at)) == (LONG)strlen(at);
    if (!Close(fh))
        ok = FALSE;
    if (!ok) {
        /* the disk is full: as it was, without the new line */
        if ((fh = Open((STRPTR)"S:Network-Startup", MODE_NEWFILE))) {
            Write(fh, b, strlen(b));
            Close(fh);
        }
        snprintf(err, elen, "S:Network-Startup could not be written.\nIs the disk full?");
    }
    FreeVec(b);
    return ok;
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

enum {
    G_LIST = 1, G_NEW, G_REMOVE, G_NAME, G_DEVICE, G_UNIT, G_BOOT, G_MODE, G_ADDR, G_MASK, G_GW,
    G_DNS1, G_DNS2, G_NETS, G_SCAN, G_SSID, G_PSK, G_SAVE, G_APPLY, G_TEST, G_SPEED, G_CLOSE,
    G_STACK, G_OPTS, G_STATUS
};

/* shown by window.class when the pointer rests on a gadget */
static struct HintInfo hints[] = {
    { G_LIST, -1, (STRPTR)"The network interfaces and what each does now", 0 },
    { G_NEW, -1, (STRPTR)"Make a new interface", 0 },
    { G_REMOVE, -1, (STRPTR)"Take this interface out (a copy is kept)", 0 },
    { G_NAME, -1, (STRPTR)"The name of the interface, as the network commands show it", 0 },
    { G_DEVICE, -1, (STRPTR)"The driver of the network card", 0 },
    { G_UNIT, -1, (STRPTR)"Which card, if there are more: 0 is the first", 0 },
    { G_BOOT, -1, (STRPTR)"Start this interface together with the Amiga", 0 },
    { G_MODE, -1, (STRPTR)"Where the address comes from: DHCP asks the router", 0 },
    { G_ADDR, -1, (STRPTR)"This Amiga's address, such as 192.168.1.20", 0 },
    { G_MASK, -1, (STRPTR)"Usually 255.255.255.0", 0 },
    { G_GW, -1, (STRPTR)"The router's address, the way to the Internet", 0 },
    { G_DNS1, -1, (STRPTR)"Finds names such as aminet.net; often the router", 0 },
    { G_DNS2, -1, (STRPTR)"A second one, if the first does not answer", 0 },
    { G_NETS, -1, (STRPTR)"The Wi-Fi networks found by Scan", 0 },
    { G_SCAN, -1, (STRPTR)"Look for Wi-Fi networks", 0 },
    { G_SSID, -1, (STRPTR)"The name of the Wi-Fi network", 0 },
    { G_PSK, -1, (STRPTR)"The password of the Wi-Fi network", 0 },
    { G_SAVE, -1, (STRPTR)"Keep the settings, for the next start", 0 },
    { G_APPLY, -1, (STRPTR)"Keep the settings and use them now", 0 },
    { G_TEST, -1, (STRPTR)"Try a real connection to the Internet", 0 },
    { G_SPEED, -1, (STRPTR)"Measure how fast the Internet is (uses some MB)", 0 },
    { G_CLOSE, -1, (STRPTR)"Close, without saving", 0 },
    { G_STACK, -1, (STRPTR)"The TCP/IP stack that runs now", 0 },
    { G_OPTS, -1, (STRPTR)"The stack's own settings, or another stack", 0 },
    { -1, -1, NULL, 0 }
};

static Object *win, *gad[G_STATUS + 1];
static struct Window *w;
static struct List iflist, netlist, devlist, modelist;
static struct ColumnInfo ifcols[] = { { 40, (STRPTR)"Interface", 0 }, { 60, (STRPTR)"Now", 0 }, { -1, NULL, 0 } };
static struct ColumnInfo netcols[] = { { 60, (STRPTR)"Network", 0 }, { 22, (STRPTR)"Signal", 0 }, { 18, (STRPTR)"Security", 0 }, { -1, NULL, 0 } };
static const char *modes[] = { "Automatic (DHCP)", "Manual", "Link-local (no server)", "From the connection (PPP)", NULL };

static void set(int g, ULONG tag, ULONG val)
{
    /* some classes leave the drawing to the caller */
    if (SetGadgetAttrs((struct Gadget *)gad[g], w, NULL, tag, val, TAG_DONE) && w)
        RefreshGList((struct Gadget *)gad[g], w, NULL, 1);
}

static ULONG get(int g, ULONG tag)
{
    ULONG v = 0;
    GetAttr(tag, gad[g], &v);
    return v;
}

static void get_str(int g, char *out, ULONG len)
{
    STRPTR s = (STRPTR)get(g, STRINGA_TextVal);
    strncpy(out, s ? (char *)s : "", len - 1);
    out[len - 1] = 0;
    trim(out);
}

static void status(const char *s)
{
    strncpy(msg, s, sizeof(msg) - 1);
    if (w)
        set(G_STATUS, GA_Text, (ULONG)msg);
}

static void fill_ifaces(void)
{
    struct Node *n;
    int i;
    if (w)
        set(G_LIST, LISTBROWSER_Labels, ~0UL);
    FreeListBrowserList(&iflist);
    NewList(&iflist);
    for (i = 0; i < nifs; i++)
        if ((n = AllocListBrowserNode(2, LBNA_Column, 0, LBNCA_Text, (ULONG)ifs[i].name,
                                      LBNA_Column, 1, LBNCA_Text, (ULONG)ifs[i].now, TAG_DONE)))
            AddTail(&iflist, n);
    if (w)
        SetGadgetAttrs((struct Gadget *)gad[G_LIST], w, NULL, LISTBROWSER_Labels, (ULONG)&iflist,
                       LISTBROWSER_Selected, cur, TAG_DONE);
}

static void fill_nets(void)
{
    struct Node *n;
    int i;
    if (w)
        set(G_NETS, LISTBROWSER_Labels, ~0UL);
    FreeListBrowserList(&netlist);
    NewList(&netlist);
    for (i = 0; i < nnets; i++)
        if ((n = AllocListBrowserNode(3, LBNA_Column, 0, LBNCA_Text, (ULONG)nets[i].row[0],
                                      LBNA_Column, 1, LBNCA_Text, (ULONG)nets[i].row[1],
                                      LBNA_Column, 2, LBNCA_Text, (ULONG)nets[i].row[2], TAG_DONE)))
            AddTail(&netlist, n);
    if (w)
        set(G_NETS, LISTBROWSER_Labels, (ULONG)&netlist);
}

static int dev_index(const char *d)
{
    int i;
    for (i = 0; i < ndevs; i++)
        if (!Stricmp((STRPTR)devnames[i], (STRPTR)d))
            return i;
    return -1;
}

static void make_choosers(void)
{
    struct Node *n;
    int i;
    NewList(&devlist);
    NewList(&modelist);
    for (i = 0; i < ndevs; i++)
        if ((n = AllocChooserNode(CNA_Text, (ULONG)devnames[i], TAG_DONE)))
            AddTail(&devlist, n);
    for (i = 0; modes[i]; i++)
        if ((n = AllocChooserNode(CNA_Text, (ULONG)modes[i], TAG_DONE)))
            AddTail(&modelist, n);
}

static void free_choosers(void)
{
    struct Node *n;
    while ((n = RemHead(&devlist)))
        FreeChooserNode(n);
    while ((n = RemHead(&modelist)))
        FreeChooserNode(n);
}

/* the fields enabled as the mode and the device allow */
static void ghost(void)
{
    Iface *f = cur >= 0 ? &ifs[cur] : NULL;
    BOOL none = !f, manual = f && f->mode == MODE_MANUAL, wl = f && f->wireless;
    int g;
    for (g = G_NAME; g <= G_PSK; g++) {
        BOOL off = none;
        if (g == G_ADDR || g == G_MASK || g == G_GW)
            off = none || !manual;
        if (g >= G_NETS && g <= G_PSK)
            off = none || !wl;
        set(g, GA_Disabled, off);
    }
    if (foreign())
        for (none = TRUE, g = G_NAME; g <= G_PSK; g++)
            set(g, GA_Disabled, TRUE);
    set(G_NEW, GA_Disabled, foreign());
    set(G_REMOVE, GA_Disabled, none);
    set(G_SAVE, GA_Disabled, none);
    set(G_APPLY, GA_Disabled, none);
    RefreshGList((struct Gadget *)gad[G_LIST], w, NULL, -1);
}

/* manual: what is set; DHCP: what the server gave, greyed */
static void show_addr(Iface *f)
{
    BOOL given = f->mode != MODE_MANUAL && f->live && f->liveaddr[0];
    set(G_ADDR, STRINGA_TextVal, (ULONG)(given ? f->liveaddr : f->addr));
    set(G_MASK, STRINGA_TextVal, (ULONG)(given ? f->livemask : f->mask[0] ? f->mask : "255.255.255.0"));
    set(G_GW, STRINGA_TextVal, (ULONG)(f->mode != MODE_MANUAL ? (f->live ? livegw : "") : gateway));
}

static void show(int i)
{
    Iface *f;
    cur = i;
    if (i < 0 || i >= nifs) {
        cur = -1;
        ghost();
        return;
    }
    f = &ifs[i];
    if (!foreign())
        check_wireless(f);
    set(G_NAME, STRINGA_TextVal, (ULONG)f->name);
    if (dev_index(f->device) >= 0)
        set(G_DEVICE, CHOOSER_Selected, dev_index(f->device));
    set(G_UNIT, INTEGER_Number, f->unit);
    set(G_BOOT, CHECKBOX_Checked, f->atboot);
    set(G_MODE, CHOOSER_Selected, f->mode);
    show_addr(f);
    if (!f->wireless) {
        nnets = 0;
        fill_nets();
    }
    ghost();
    {
        char s[120];
        if (f->device[0] && dev_index(f->device) < 0)
            snprintf(s, sizeof(s), "%s: %s - its device is not in DEVS:Networks", f->name, f->now);
        else
            snprintf(s, sizeof(s), "%s: %s%s%s%s", f->name, f->now, link_speed(f),
                     f->live && f->state == SM_Up && livegw[0] ? ", gateway " : "",
                     f->live && f->state == SM_Up ? livegw : "");
        status(s);
    }
}

/* the fields into ifs[cur] and the globals; FALSE (and a message) if one is wrong */
static BOOL take(char *err, ULONG elen)
{
    Iface *f = &ifs[cur];
    char name[32];
    ULONG d;
    int i;
    get_str(G_NAME, name, sizeof(name));
    if (!name[0] || strpbrk(name, "/:#?*()|~[]% \"';=<>")) {
        snprintf(err, elen, "The name of an interface is one word,\nwithout spaces and signs such as / : # ? * \".");
        return FALSE;
    }
    for (i = 0; i < nifs; i++)
        if (i != cur && !Stricmp((STRPTR)ifs[i].name, (STRPTR)name)) {
            snprintf(err, elen, "There is an interface \"%s\" already.", name);
            return FALSE;
        }
    /* a new name: save_iface renames the file, after the checks */
    strcpy(f->name, name);
    d = get(G_DEVICE, CHOOSER_Selected);
    if (ndevs && d < (ULONG)ndevs && Stricmp((STRPTR)devnames[d], (STRPTR)f->device)) {
        strcpy(f->device, devnames[d]);
        f->wchecked = f->wireless = FALSE;
    }
    if (!f->device[0]) {
        snprintf(err, elen, "Pick the device of the network card.");
        return FALSE;
    }
    f->unit = (LONG)get(G_UNIT, INTEGER_Number);
    f->atboot = get(G_BOOT, CHECKBOX_Checked) != 0;
    f->mode = (int)get(G_MODE, CHOOSER_Selected);
    get_str(G_ADDR, f->addr, sizeof(f->addr));
    get_str(G_MASK, f->mask, sizeof(f->mask));
    get_str(G_GW, gateway, sizeof(gateway));
    get_str(G_DNS1, dns1, sizeof(dns1));
    get_str(G_DNS2, dns2, sizeof(dns2));
    get_str(G_SSID, ssid, sizeof(ssid));
    get_str(G_PSK, psk, sizeof(psk));
    if (f->mode == MODE_MANUAL) {
        if (!ip_ok(f->addr, FALSE)) {
            snprintf(err, elen, "The address is four numbers 0-255\nwith dots, like 192.168.1.20.");
            return FALSE;
        }
        if (!ip_ok(f->mask, FALSE)) {
            snprintf(err, elen, "The netmask is like 255.255.255.0.");
            return FALSE;
        }
        if (!ip_ok(gateway, TRUE)) {
            snprintf(err, elen, "The gateway is an address like 192.168.1.1,\nor empty.");
            return FALSE;
        }
    }
    if (!ip_ok(dns1, TRUE) || !ip_ok(dns2, TRUE)) {
        snprintf(err, elen, "A DNS server is an address like 1.1.1.1,\nor empty.");
        return FALSE;
    }
    check_wireless(f);
    return TRUE;
}

/* while a question waits for its answer, or work goes on, the window takes
 * no clicks: they would come later, and mean another interface */
static struct Requester lockreq;
static int locks;

static void lock_win(void)
{
    if (w && !locks++) {
        InitRequester(&lockreq);
        Request(&lockreq, w);
        SetWindowPointer(w, WA_BusyPointer, TRUE, TAG_DONE);
    }
}

static void unlock_win(void)
{
    if (w && locks && !--locks) {
        EndRequest(&lockreq, w);
        SetWindowPointer(w, WA_BusyPointer, FALSE, TAG_DONE);
    }
}

static LONG easy(struct EasyStruct *es, const char *text)
{
    LONG r;
    lock_win();
    r = EasyRequest(w, es, NULL, (ULONG)text);
    unlock_win();
    return r;
}

static void request(const char *text)
{
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"ZorroNet", (STRPTR)"%s", (STRPTR)"OK" };
    easy(&es, text);
}

static BOOL ask(const char *text, const char *buttons)
{
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"ZorroNet", (STRPTR)"%s", (STRPTR)buttons };
    return easy(&es, text) == 1;
}

/* another interface started at boot with a fixed address */
static BOOL other_manual(void)
{
    int i;
    for (i = 0; i < nifs; i++)
        if (i != cur && ifs[i].atboot && ifs[i].filemode == MODE_MANUAL && ifs[i].file[0])
            return TRUE;
    return FALSE;
}

static BOOL do_save(void)
{
    static char err[200];
    Iface *f;
    if (cur < 0)
        return FALSE;
    f = &ifs[cur];
    err[0] = 0;
    if (!take(err, sizeof(err)) || !save_iface(f, err, sizeof(err)) ||
        !save_globals(f->mode == MODE_MANUAL, f->mode != MODE_MANUAL && other_manual(), err, sizeof(err)) || (f->wireless && !save_wireless(err, sizeof(err)))) {
        request(err);
        return FALSE;
    }
    if (f->wireless && ssid[0] && !startup_has_wm()) {
        if (!exists("C:WirelessManager"))
            request("The Wi-Fi network is saved, but C:WirelessManager\n"
                    "is missing: it joins the network and is needed\nfor WPA. Install it, then Apply.");
        else if (ask("For Wi-Fi, WirelessManager has to start before the\n"
                     "network. Add it to S:Network-Startup?\n(the old one goes to ENVARC:ZorroNet)", "Add|Not now")
                 && !startup_add_wm(f, err, sizeof(err)))
            request(err);
    }
    status("Saved. Apply starts the interface with it.");
    return TRUE;
}

/* the interface again, with what was saved. A running one gets its
 * address with ConfigureNetInterface (Roadshow cannot always take an
 * interface away while it runs); one not running is added. */
static void do_apply(void)
{
    char cmd[300], s[140];
    Iface *f;
    LONG rc;
    if (!do_save())
        return;
    f = &ifs[cur];
    if (!can_set()) {
        request("No TCP/IP stack is running. The settings are saved\nand used when the network starts.");
        return;
    }
    if (f->live && Stricmp((STRPTR)f->livename, (STRPTR)f->name)) {
        request("The settings are saved. The new name of a\nrunning interface is used after a restart.");
        return;
    }
    if (f->live && (Stricmp((STRPTR)f->livedev, (STRPTR)f->device) || f->liveunit != f->unit)) {
        request("The settings are saved. A new device or unit\nfor a running interface is used after a restart.");
        return;
    }
    if (f->live && f->mode == MODE_PEER) {
        status("Saved. A PPP connection uses it when it connects again.");
        return;
    }
    lock_win();
    status(f->mode == MODE_DHCP ? "Asking the DHCP server for an address..." : "Setting the address...");
    if (f->wireless && ssid[0] && exists("C:WirelessManager") && !FindTask((STRPTR)"WirelessManager")) {
        snprintf(cmd, sizeof(cmd), "Run <>NIL: C:WirelessManager DEVICE=%s UNIT=%ld", f->device, (long)f->unit);
        run(cmd);
        Delay(150);                     /* it joins the network */
    }
    read_livegw();
    /* a fixed default route would stand in the way of the new one */
    if (livegw[0] && (f->mode != MODE_MANUAL || strcmp(livegw, gateway))) {
        snprintf(cmd, sizeof(cmd), "DeleteNetRoute QUIET DEFAULT=%s", livegw);
        run(cmd);
    }
    if (!f->live) {
        snprintf(cmd, sizeof(cmd), "AddNetInterface \"%s\" QUIET TIMEOUT=20", f->file);
        rc = run(cmd);
    } else if (f->mode == MODE_MANUAL) {
        snprintf(cmd, sizeof(cmd), "ConfigureNetInterface \"%s\" QUIET ADDRESS=%s NETMASK=%s UP", f->name,
                 f->addr, f->mask);
        rc = run(cmd);
    } else {
        /* Roadshow asks only when the interface has no address */
        char was[16], wasmask[16];
        strcpy(was, f->liveaddr);
        strcpy(wasmask, f->livemask);
        if (was[0]) {
            snprintf(cmd, sizeof(cmd), "ConfigureNetInterface \"%s\" QUIET DELETEADDR=%s", f->name, was);
            run(cmd);
        }
        if (f->mode == MODE_DHCP)
            snprintf(cmd, sizeof(cmd), "ConfigureNetInterface \"%s\" QUIET CONFIGURE=DHCP TIMEOUT=20", f->name);
        else
            snprintf(cmd, sizeof(cmd), "ConfigureNetInterface \"%s\" QUIET CONFIGURE=%s", f->name,
                     f->wireless ? "FASTAUTO" : "AUTO");
        run(cmd);
        read_live();
        rc = f->liveaddr[0] ? 0 : 10;
        if (rc && was[0]) {
            /* nothing came: the old address back, not no network at all */
            snprintf(cmd, sizeof(cmd), "ConfigureNetInterface \"%s\" QUIET ADDRESS=%s NETMASK=%s UP", f->name,
                     was, wasmask);
            run(cmd);
            if (livegw[0] && f->mode == MODE_DHCP) {
                snprintf(cmd, sizeof(cmd), "AddNetRoute QUIET DEFAULT=%s", livegw);
                run(cmd);
            }
        }
    }
    if (rc == 0 && f->mode == MODE_MANUAL && gateway[0] && (!livegw[0] || strcmp(livegw, gateway) || !f->live)) {
        snprintf(cmd, sizeof(cmd), "AddNetRoute QUIET DEFAULT=%s", gateway);
        run(cmd);
    }
    if (rc == 0 && f->mode != MODE_MANUAL && stack.kind == TS_NETXDUO) {
        /* it does not put the router of the lease back once the default
         * route was deleted (above) */
        read_livegw();
        if (!livegw[0] && leasegw[0]) {
            snprintf(cmd, sizeof(cmd), "AddNetRoute QUIET DEFAULT=%s", leasegw);
            run(cmd);
        }
    }
    if (rc == 0)
        sync_dns();
    read_live();
    read_livegw();
    fill_ifaces();
    show_addr(f);
    RefreshGList((struct Gadget *)gad[G_LIST], w, NULL, -1);
    unlock_win();
    if (rc == 0) {
        snprintf(s, sizeof(s), "%s: %s%s%s%s", f->name, f->now, link_speed(f), livegw[0] ? ", gateway " : "", livegw);
        status(s);
    } else
        request(f->mode == MODE_DHCP ? (f->live ? "No address came, so the old one is back.\nIs the cable in, and is there a DHCP server\n(a router) on the network?"
                                                : "No address came. Is the cable in, and is\nthere a DHCP server (a router) on the network?")
                                     : "The interface did not start. Are the device\nand the unit right?");
}

/* Test, Speed Test: the same program, started as "ZorroNet TEST" in a window of its
 * own, so that a slow answer does not hold this one */
static void do_test(const char *what, const char *window)
{
    char cmd[300];
    BPTR con, l = Lock((STRPTR)"PROGDIR:ZorroNet", SHARED_LOCK);
    BOOL ok;
    cmd[0] = '"';
    ok = l && NameFromLock(l, (STRPTR)cmd + 1, sizeof(cmd) - 10);
    if (l)
        UnLock(l);
    if (!ok) {
        status("The test could not be started.");
        return;
    }
    strcat(cmd, "\" ");
    strcat(cmd, what);
    if (!(con = Open((STRPTR)window, MODE_NEWFILE)))
        return;
    if (SystemTags((STRPTR)cmd, SYS_Input, con, SYS_Output, 0, SYS_Asynch, TRUE, NP_StackSize, 16384, TAG_DONE) == -1)
        Close(con);
}

/* The settings program of the stack, and one that changes the stack
 * (CaffeineOS has TCPStackSelector). The first that exists is taken;
 * ENVARC:ZorroNet/Programs can name others: "settings=..." and "selector=..." */
static const struct { int kind; const char *path; } owntools[] = {
    { TS_MIAMI, "Miami:MiamiDx" }, { TS_MIAMI, "Miami:Miami" },
    { TS_GENESIS, "SYS:Prefs/Genesis" }, { TS_GENESIS, "SYS:System/Networks/Genesis" },
    { TS_GENESIS, "Genesis:Genesis" }, { TS_GENESIS, "AmiTCP:Genesis" },
    { TS_NETXDUO, "SYS:Prefs/NetPrefs" }, { TS_NETXDUO, "C:NetPrefs" },
    { TS_BSDNET, "SYS:Prefs/NetCtrl" }, { TS_BSDNET, "SYS:Utilities/NetCtrl" },
    { TS_NONE, "SYS:Prefs/TCPStackSelector" }, { TS_NONE, "SYS:System/TCPStackSelector" },
    { TS_NONE, "SYS:System/Networks/TCPStackSelector" }, { TS_NONE, "SYS:Utilities/TCPStackSelector" },
    { TS_NONE, "SYS:Tools/TCPStackSelector" }, { TS_NONE, "C:TCPStackSelector" }
};

/* quiet: no "Please insert volume Miami:" */
static BOOL tool_path(int kind, char *out, ULONG len)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR old = me->pr_WindowPtr;
    char *b, *l, *k, *v, *next;
    int i;
    out[0] = 0;
    if ((b = slurp("ENVARC:ZorroNet/Programs"))) {
        for (l = b; l && *l; l = next) {
            if ((next = strchr(l, '\n')))
                *next++ = 0;
            if (keyval(l, &k, &v) && !Stricmp((STRPTR)k, (STRPTR)(kind == TS_NONE ? "selector" : "settings")) && *v)
                snprintf(out, len, "%s", v);
        }
        FreeVec(b);
        if (out[0])
            return TRUE;
    }
    me->pr_WindowPtr = (APTR)-1;
    for (i = 0; i < (int)(sizeof(owntools) / sizeof(owntools[0])) && !out[0]; i++)
        if (owntools[i].kind == kind && exists(owntools[i].path))
            snprintf(out, len, "%s", owntools[i].path);
    me->pr_WindowPtr = old;
    return out[0] != 0;
}

/* as from Workbench when it has an icon, or else as a command */
static void start_tool(const char *path)
{
    char cmd[260];
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    BPTR out = Open((STRPTR)"CON:40/60/560/180/Network/AUTO/CLOSE/WAIT", MODE_NEWFILE);
    snprintf(cmd, sizeof(cmd), "\"%s\"", path);
    if (SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, SYS_Asynch, TRUE,
                   NP_StackSize, 32768, TAG_DONE) == -1) {
        if (in) Close(in);
        if (out) Close(out);
        status("It could not be started.");
    }
}

static void do_options(void)
{
    char own[200], sel[200], text[300];
    BOOL o = stack.kind != TS_NONE && tool_path(stack.kind, own, sizeof(own)), s = tool_path(TS_NONE, sel, sizeof(sel));
    LONG r;
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"ZorroNet", (STRPTR)"%s", NULL };
    if (!o && !s) {
        snprintf(text, sizeof(text), "%s\n\nA line \"settings=<program>\" or \"selector=<program>\"\n"
                 "in ENVARC:ZorroNet/Programs adds one here.",
                 stack.kind == TS_NONE ? "No TCP/IP stack is running, and no program\nto choose one was found." :
                 stack.api ? "This stack has no settings program of its own:\nall of it is in this window." :
                 "The settings program of this stack was not found.");
        request(text);
        return;
    }
    snprintf(text, sizeof(text), "%s%s%s%s", o ? "Settings of the stack:\n" : "", o ? own : "",
             s ? (o ? "\n\nAnother stack:\n" : "Another stack:\n") : "", s ? sel : "");
    es.es_GadgetFormat = (STRPTR)(o && s ? "Settings|Another Stack|Cancel" : o ? "Settings|Cancel" : "Another Stack|Cancel");
    r = easy(&es, text);
    if (!r)
        return;
    if (o && r == 1) {
        /* a Miami that runs already shows its window */
        BOOL up;
        Forbid();
        up = stack.kind == TS_MIAMI && FindPort((STRPTR)"MIAMI.1");
        Permit();
        if (up && exists("SYS:Rexxc/rx"))
            run("SYS:Rexxc/rx \"address MIAMI.1; SHOW\"");
        else
            start_tool(own);
    } else
        start_tool(sel);
}

#define TESTHOST "aminet.net"
#define TESTSECS 10

/* wait for a socket: 1 ready, 0 too long, -1 Ctrl+C */
static int sock_wait(LONG s, BOOL wr)
{
    fd_set f;
    struct timeval tv;
    ULONG sigs = SIGBREAKF_CTRL_C;
    LONG n;
    FD_ZERO(&f);
    FD_SET(s, &f);
    tv.tv_sec = TESTSECS;
    tv.tv_usec = 0;
    n = WaitSelect(s + 1, wr ? NULL : &f, wr ? &f : NULL, NULL, (APTR)&tv, &sigs);
    return (sigs & SIGBREAKF_CTRL_C) ? -1 : n > 0;
}

/* a TCP connection, or -1; refused: somebody did answer "no" */
static LONG test_connect(ULONG ip, UWORD port, BOOL *refused)
{
    struct sockaddr_in a;
    LONG s = socket(AF_INET, SOCK_STREAM, 0), on = 1, e = 0;
    socklen_t el = sizeof(e);
    *refused = FALSE;
    if (s < 0)
        return -1;
    memset(&a, 0, sizeof(a));
    a.sin_len = sizeof(a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = ip;
    IoctlSocket(s, FIONBIO, (APTR)&on);
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) == 0)
        return s;
    e = Errno();
    if (e == 36 /* EINPROGRESS */ && sock_wait(s, TRUE) > 0 &&
        getsockopt(s, SOL_SOCKET, SO_ERROR, (APTR)&e, &el) == 0 && e == 0)
        return s;
    *refused = e == 61;         /* ECONNREFUSED */
    CloseSocket(s);
    return -1;
}

/* a real connection, not a ping: many networks, and FS-UAE on most
 * Linux systems, do not let a ping through */
static int net_test(void)
{
    struct hostent *h;
    char b[200], ipt[16];
    ULONG ip;
    LONG s, n;
    BOOL refused;
    static const char ask[] = "HEAD / HTTP/1.0\r\nHost: " TESTHOST "\r\n\r\n";

    if (!(SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 3))) {
        PutStr((STRPTR)"No network is running (bsdsocket.library did not open).\n");
        return RETURN_FAIL;
    }
    PutStr((STRPTR)"1. The address of " TESTHOST " (DNS)... ");
    Flush(Output());
    h = gethostbyname((STRPTR)TESTHOST);
    if (!h || !h->h_addr_list[0]) {
        PutStr((STRPTR)"not found\n2. The way out, without names (1.1.1.1)... ");
        Flush(Output());
        s = test_connect(0x01010101, 53, &refused);
        if (s >= 0)
            CloseSocket(s);
        PutStr((STRPTR)(s >= 0 || refused ?
               "works\n\nThe Internet is there, but names are not found:\ncheck the DNS servers.\n" :
               "no answer\n\nNo way out to the Internet: check the interface, the\ngateway and the cable or Wi-Fi.\n"));
        CloseLibrary(SocketBase);
        return RETURN_WARN;
    }
    memcpy(&ip, h->h_addr_list[0], 4);
    ip_text(ip, ipt, sizeof(ipt));
    snprintf(b, sizeof(b), "%s\n2. A connection to it... ", ipt);
    PutStr((STRPTR)b);
    Flush(Output());
    if ((s = test_connect(ip, 80, &refused)) < 0) {
        PutStr((STRPTR)(refused ?
               "refused\n\nThe network works, but " TESTHOST " takes no\nconnections now.\n" :
               "no answer\n\nNames are found, but the connection does not get out:\ncheck the gateway. Or " TESTHOST " is down now.\n"));
        CloseLibrary(SocketBase);
        return RETURN_WARN;
    }
    PutStr((STRPTR)"open\n3. Its answer... ");
    Flush(Output());
    n = -1;
    if (send(s, (APTR)ask, sizeof(ask) - 1, 0) > 0 && sock_wait(s, FALSE) > 0)
        n = recv(s, (APTR)b, sizeof(b) - 1, 0);
    CloseSocket(s);
    CloseLibrary(SocketBase);
    if (n < 5 || strncmp(b, "HTTP/", 5)) {
        PutStr((STRPTR)"none\n\nThe connection opened, but no answer came.\n");
        return RETURN_WARN;
    }
    PutStr((STRPTR)"received\n\nThe Internet works.\n");
    return RETURN_OK;
}

/* ---- the speed test ---- */

#define SPEEDHOST "speed.cloudflare.com"    /* made for this, and takes plain HTTP */
#define SPEEDMS   8000                      /* a download is stopped after this */
#define DOWNMAX   "50000000"
#define UPMAX     8000000

static char sbuf[16384];

/* milliseconds, from any point */
static ULONG now_ms(void)
{
    struct EClockVal e;
    ULONG f = ReadEClock(&e);
    return (ULONG)(((double)e.ev_hi * 4294967296.0 + e.ev_lo) * 1000.0 / f);
}

static ULONG bits_ps(ULONG bytes, ULONG ms)
{
    return (ULONG)(bytes * 8000.0 / (ms ? ms : 1));
}

static void say(const char *t)
{
    PutStr((STRPTR)t);
    Flush(Output());
}

static void say_speed(ULONG bps)
{
    char b[64], m[32];
    fmt_bits(m, sizeof(m), bps);
    snprintf(b, sizeof(b), "%s  (%lu KB a second)\n", m, (unsigned long)(bps / 8000));
    say(b);
}

/* the shortest of a few small questions over one open connection, in ms
 * (opening a connection takes FS-UAE's network half a second, whatever
 * the line); ~0 = no answer, ~0 - 1 = Ctrl+C */
static ULONG speed_answer(ULONG ip)
{
    static const char ask[] = "GET /__down?bytes=0 HTTP/1.1\r\nHost: " SPEEDHOST
                              "\r\nUser-Agent: ZorroNet\r\n\r\n";
    BOOL refused;
    LONG s = test_connect(ip, 80, &refused);
    ULONG t, best = ~0UL;
    int i, r = 0;
    if (s < 0)
        return ~0UL;
    for (i = 0; i < 6; i++) {
        t = now_ms();
        if (send(s, (APTR)ask, sizeof(ask) - 1, 0) <= 0 || (r = sock_wait(s, FALSE)) <= 0 ||
            recv(s, sbuf, sizeof(sbuf), 0) <= 0)
            break;
        t = now_ms() - t;
        if (t < best)
            best = t;
    }
    CloseSocket(s);
    return r < 0 ? ~0UL - 1 : best;
}

/* 0 = it failed, -1UL = Ctrl+C */
static ULONG speed_down(ULONG ip)
{
    static const char ask[] = "GET /__down?bytes=" DOWNMAX " HTTP/1.0\r\nHost: " SPEEDHOST
                              "\r\nUser-Agent: ZorroNet\r\n\r\n";
    BOOL refused;
    LONG s = test_connect(ip, 80, &refused), n;
    ULONG t0 = 0, t = 0, got = 0;
    int r = 0;
    if (s < 0)
        return 0;
    if (send(s, (APTR)ask, sizeof(ask) - 1, 0) > 0) {
        while ((r = sock_wait(s, FALSE)) > 0 && (n = recv(s, sbuf, sizeof(sbuf) - 1, 0)) > 0) {
            t = now_ms();
            if (!t0) {          /* the header; the clock starts here */
                sbuf[n] = 0;
                if (strncmp(sbuf, "HTTP/", 5) || strncmp(sbuf + 8, " 200", 4))
                    break;
                t0 = t;
                continue;
            }
            got += n;
            if (t - t0 >= SPEEDMS)
                break;
        }
    }
    CloseSocket(s);
    return r < 0 ? ~0UL : got ? bits_ps(got, t - t0) : 0;
}

/* sends size bytes; the clock stops when the server says it has them all:
 * what send() took may still wait in a buffer on the way */
static ULONG speed_up(ULONG ip, ULONG size)
{
    BOOL refused;
    LONG s = test_connect(ip, 80, &refused), n;
    ULONG t0, left = size, t = 0;
    int r = 1;
    if (s < 0)
        return 0;
    snprintf(sbuf, sizeof(sbuf), "POST /__up HTTP/1.0\r\nHost: " SPEEDHOST "\r\nUser-Agent: ZorroNet\r\n"
             "Content-Type: application/octet-stream\r\nContent-Length: %lu\r\n\r\n", (unsigned long)size);
    t0 = now_ms();
    if (send(s, sbuf, strlen(sbuf), 0) > 0) {
        memset(sbuf, 'Z', sizeof(sbuf));
        while (left && (r = sock_wait(s, TRUE)) > 0) {
            n = send(s, sbuf, left < 8192 ? left : 8192, 0);
            if (n < 0 && Errno() == 35 /* EWOULDBLOCK */)
                continue;
            if (n <= 0)
                break;
            left -= n;
        }
        if (!left && (r = sock_wait(s, FALSE)) > 0 && (n = recv(s, sbuf, sizeof(sbuf) - 1, 0)) > 12 &&
            !strncmp(sbuf + 8, " 200", 4))
            t = now_ms();
    }
    CloseSocket(s);
    return r < 0 ? ~0UL : t ? bits_ps(size, t - t0) : 0;
}

static int net_speed(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct timerequest *tr = port ? (struct timerequest *)CreateIORequest(port, sizeof(*tr)) : NULL;
    struct hostent *h;
    ULONG ip, v = 0, best = ~0UL;
    int rc = RETURN_WARN;
    char b[80];

    if (!tr || OpenDevice((STRPTR)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)tr, 0)) {
        say("No timer.\n");
        rc = RETURN_FAIL;
        goto out;
    }
    TimerBase = tr->tr_node.io_Device;
    if (!(SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 3))) {
        say("No network is running (bsdsocket.library did not open).\n");
        rc = RETURN_FAIL;
        goto out;
    }
    say("Speed test with " SPEEDHOST " (Ctrl+C stops it)\n\n");
    h = gethostbyname((STRPTR)SPEEDHOST);
    if (!h || !h->h_addr_list[0]) {
        say("Its address was not found. Test tells what is wrong.\n");
        goto out;
    }
    memcpy(&ip, h->h_addr_list[0], 4);
    say("Answer time  ");
    best = speed_answer(ip);
    if (best == ~0UL - 1) {
        v = ~0UL;
        goto out;
    }
    if (best == ~0UL) {
        say("no answer. Test tells what is wrong.\n");
        goto out;
    }
    snprintf(b, sizeof(b), "%lu ms\nDownload     ", (unsigned long)best);
    say(b);
    v = speed_down(ip);
    if (v == ~0UL)
        goto out;
    if (v)
        say_speed(v);
    else
        say("failed\n");
    rc = v ? RETURN_OK : RETURN_WARN;
    say("Upload       ");
    /* a small one tells how much fits in about 5 seconds */
    v = speed_up(ip, 65536);
    if (v && v != ~0UL) {
        ULONG size = v / 8 * 5;
        if (size > UPMAX)
            size = UPMAX;
        if (size > 65536)
            v = speed_up(ip, size);
    }
    if (v == ~0UL)
        goto out;
    if (v)
        say_speed(v);
    else {
        say("failed\n");
        rc = RETURN_WARN;
    }
    say("\nThe slowest part sets the speed: the line, the network\ncard or the processor of the Amiga.\n");
out:
    if (v == ~0UL) {
        say("stopped\n");
        rc = RETURN_WARN;
    }
    if (SocketBase)
        CloseLibrary(SocketBase);
    if (TimerBase)
        CloseDevice((struct IORequest *)tr);
    if (tr)
        DeleteIORequest((struct IORequest *)tr);
    if (port)
        DeleteMsgPort(port);
    return rc;
}

static void do_new(void)
{
    Iface *f;
    int k;
    if (nifs >= MAXIF)
        return;
    f = &ifs[nifs];
    memset(f, 0, sizeof(*f));
    for (k = 1; k < 100; k++) {
        int i;
        snprintf(f->name, sizeof(f->name), "Net%d", k);
        for (i = 0; i < nifs && Stricmp((STRPTR)ifs[i].name, (STRPTR)f->name); i++)
            ;
        if (i == nifs)
            break;
    }
    f->atboot = TRUE;
    f->mode = MODE_DHCP;
    if (ndevs)
        strcpy(f->device, devnames[0]);
    strcpy(f->now, "new, not saved");
    nifs++;
    cur = nifs - 1;
    fill_ifaces();
    show(cur);
    status("A new interface: pick its device, then Save.");
}

static void do_remove(void)
{
    char t[200], old[160], cmd[100];
    Iface *f;
    if (cur < 0)
        return;
    f = &ifs[cur];
    snprintf(t, sizeof(t), "Remove the interface \"%s\"?\n%s", f->name,
             f->live ? "It is switched off now, and its settings deleted\n(a copy goes to ENVARC:ZorroNet)." :
                       "Its settings are deleted\n(a copy goes to ENVARC:ZorroNet).");
    if (!ask(t, "Remove|Cancel"))
        return;
    if (f->file[0]) {
        /* the copy first: without it nothing is removed */
        ensure_dir("ENVARC:ZorroNet");
        snprintf(old, sizeof(old), "ENVARC:ZorroNet/%s.removed", f->name);
        if (!copy_file(f->file, old)) {
            ask("The copy in ENVARC:ZorroNet could not be written,\nso nothing was removed.", "OK");
            return;
        }
    }
    if (f->live) {
        snprintf(cmd, sizeof(cmd), "ConfigureNetInterface \"%s\" QUIET DOWN", f->livename);
        run(cmd);
    }
    if (f->file[0]) {
        if (!DeleteFile((STRPTR)f->file)) {
            request("Its file could not be deleted: is it, or\nthe disk, protected? It is still there.");
            read_live();
            fill_ifaces();
            show(cur);
            return;
        }
        snprintf(old, sizeof(old), "%s.info", f->file);
        DeleteFile((STRPTR)old);
    }
    memmove(&ifs[cur], &ifs[cur + 1], (nifs - cur - 1) * sizeof(Iface));
    nifs--;
    cur = nifs ? 0 : -1;
    fill_ifaces();
    show(cur);
}

static void load_all(void)
{
    int i;
    nifs = 0;
    if (foreign()) {
        read_foreign();
        return;
    }
    scan_dir(IFDIR, TRUE);
    scan_dir(OFFDIR, FALSE);
    qsort(ifs, nifs, sizeof(Iface), cmp_iface);
    read_live();
    read_livegw();
    read_globals();
    if (own_keys())
        for (i = 0; i < nifs; i++)
            if (ifs[i].atboot && (ifs[i].gw[0] || ifs[i].dns[0][0])) {
                strcpy(gateway, ifs[i].gw);
                strcpy(dns1, ifs[i].dns[0]);
                strcpy(dns2, ifs[i].dns[1]);
                break;
            }
    /* left in the interface's file by another stack: not lost */
    for (i = 0; i < nifs; i++) {
        if (ifs[i].atboot && !gateway[0])
            strcpy(gateway, ifs[i].gw);
        if (ifs[i].atboot && !dns1[0]) {
            strcpy(dns1, ifs[i].dns[0]);
            strcpy(dns2, ifs[i].dns[1]);
        }
    }
    read_wireless();
    read_devices();
}

static struct MsgPort *myport;

static void drop_port(void)
{
    if (myport) {
        RemPort(myport);
        DeleteMsgPort(myport);
        myport = NULL;
    }
}

int main(int argc, char **argv)
{
    struct Screen *scr;
    ULONG sigmask, sig;
    BOOL done = FALSE;
    int tick = 0;

    if (argc == 2 && !Stricmp((STRPTR)argv[1], (STRPTR)"TEST"))
        return net_test();
    if (argc == 2 && !Stricmp((STRPTR)argv[1], (STRPTR)"SPEED"))
        return net_speed();

    /* one ZorroNet: a second start brings the first to the front */
    {
        struct MsgPort *other;
        Forbid();
        if ((other = FindPort((STRPTR)"ZORRONET")))
            Signal(other->mp_SigTask, SIGBREAKF_CTRL_F);
        Permit();
        if (other)
            return RETURN_OK;
        if ((myport = CreateMsgPort())) {
            myport->mp_Node.ln_Name = (char *)"ZORRONET";
            myport->mp_Node.ln_Pri = 0;
            AddPort(myport);
        }
    }
    if (!(scr = LockPubScreen(NULL))) {
        drop_port();
        return RETURN_FAIL;
    }
    load_all();
    snprintf(stacktext, sizeof(stacktext), "TCP/IP stack: %s", stack.name);
    {
        char *u = strchr(stacktext, '_');       /* a button would underline what follows */
        if (u)
            *u = ' ';
    }
    NewList(&iflist);
    NewList(&netlist);
    make_choosers();
    fill_ifaces();
    fill_nets();

    win = WindowObject,
        WA_Title, (ULONG)"ZorroNet - Network",
        WA_PubScreen, (ULONG)scr,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Width, scr->Width < 700 ? scr->Width : 640,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY | IDCMP_INTUITICKS,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_GadgetHelp, TRUE, WINDOW_HintInfo, (ULONG)hints,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, gad[G_STACK] = ButtonObject, GA_ID, G_STACK,
                    GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                    BUTTON_Transparent, TRUE, GA_Text, (ULONG)stacktext,
                End,
                LAYOUT_AddChild, gad[G_OPTS] = ButtonObject, GA_ID, G_OPTS, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"Stack _Options...", End,
                CHILD_WeightedWidth, 0,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                /* the interfaces */
                LAYOUT_AddChild, VLayoutObject,
                    LAYOUT_AddChild, gad[G_LIST] = ListBrowserObject,
                        GA_ID, G_LIST, GA_RelVerify, TRUE,
                        LISTBROWSER_ColumnInfo, (ULONG)ifcols, LISTBROWSER_ColumnTitles, TRUE,
                        LISTBROWSER_Labels, (ULONG)&iflist, LISTBROWSER_ShowSelected, TRUE,
                    End,
                    LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
                        LAYOUT_AddChild, gad[G_NEW] = ButtonObject, GA_ID, G_NEW, GA_RelVerify, TRUE, GA_Text, (ULONG)"_New", End,
                        LAYOUT_AddChild, gad[G_REMOVE] = ButtonObject, GA_ID, G_REMOVE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Remove...", End,
                    End,
                    CHILD_WeightedHeight, 0,
                End,
                CHILD_WeightedWidth, 40,
                /* its settings */
                LAYOUT_AddChild, VLayoutObject,
                    LAYOUT_AddChild, VLayoutObject,
                        LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_Label, (ULONG)"Interface",
                        LAYOUT_AddChild, gad[G_NAME] = StringObject, GA_ID, G_NAME, GA_RelVerify, TRUE,
                            STRINGA_MaxChars, 31, End,
                        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Name", End,
                        LAYOUT_AddChild, HLayoutObject,
                            LAYOUT_AddChild, gad[G_DEVICE] = ChooserObject, GA_ID, G_DEVICE, GA_RelVerify, TRUE,
                                CHOOSER_Labels, (ULONG)&devlist, CHOOSER_MaxLabels, 16, End,
                            LAYOUT_AddChild, gad[G_UNIT] = IntegerObject, GA_ID, G_UNIT, GA_RelVerify, TRUE,
                                INTEGER_Minimum, 0, INTEGER_Maximum, 99, INTEGER_MaxChars, 2, End,
                            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Unit", End,
                            CHILD_WeightedWidth, 25,
                        End,
                        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Device", End,
                        LAYOUT_AddChild, gad[G_BOOT] = CheckBoxObject, GA_ID, G_BOOT, GA_RelVerify, TRUE,
                            GA_Text, (ULONG)"Start at boot", End,
                    End,
                    LAYOUT_AddChild, VLayoutObject,
                        LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_Label, (ULONG)"Address",
                        LAYOUT_AddChild, gad[G_MODE] = ChooserObject, GA_ID, G_MODE, GA_RelVerify, TRUE,
                            CHOOSER_Labels, (ULONG)&modelist, End,
                        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Get it", End,
                        LAYOUT_AddChild, gad[G_ADDR] = StringObject, GA_ID, G_ADDR, GA_RelVerify, TRUE,
                            STRINGA_MaxChars, 15, End,
                        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"IP address", End,
                        LAYOUT_AddChild, gad[G_MASK] = StringObject, GA_ID, G_MASK, GA_RelVerify, TRUE,
                            STRINGA_MaxChars, 15, End,
                        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Netmask", End,
                        LAYOUT_AddChild, gad[G_GW] = StringObject, GA_ID, G_GW, GA_RelVerify, TRUE,
                            STRINGA_MaxChars, 15, STRINGA_TextVal, (ULONG)gateway, End,
                        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Gateway", End,
                        LAYOUT_AddChild, HLayoutObject,
                            LAYOUT_AddChild, gad[G_DNS1] = StringObject, GA_ID, G_DNS1, GA_RelVerify, TRUE,
                                STRINGA_MaxChars, 15, STRINGA_TextVal, (ULONG)dns1, End,
                            LAYOUT_AddChild, gad[G_DNS2] = StringObject, GA_ID, G_DNS2, GA_RelVerify, TRUE,
                                STRINGA_MaxChars, 15, STRINGA_TextVal, (ULONG)dns2, End,
                        End,
                        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"DNS servers", End,
                    End,
                    LAYOUT_AddChild, VLayoutObject,
                        LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_Label, (ULONG)"Wi-Fi",
                        LAYOUT_AddChild, gad[G_NETS] = ListBrowserObject, GA_ID, G_NETS, GA_RelVerify, TRUE,
                            LISTBROWSER_ColumnInfo, (ULONG)netcols, LISTBROWSER_ColumnTitles, TRUE,
                            LISTBROWSER_Labels, (ULONG)&netlist, LISTBROWSER_ShowSelected, TRUE,
                        End,
                        CHILD_MinHeight, scr->Font->ta_YSize * 5,
                        LAYOUT_AddChild, HLayoutObject,
                            LAYOUT_AddChild, gad[G_SSID] = StringObject, GA_ID, G_SSID, GA_RelVerify, TRUE,
                                STRINGA_MaxChars, 32, STRINGA_TextVal, (ULONG)ssid, End,
                            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Network", End,
                            LAYOUT_AddChild, gad[G_SCAN] = ButtonObject, GA_ID, G_SCAN, GA_RelVerify, TRUE,
                                GA_Text, (ULONG)"_Scan", End,
                            CHILD_WeightedWidth, 20,
                        End,
                        LAYOUT_AddChild, gad[G_PSK] = StringObject, GA_ID, G_PSK, GA_RelVerify, TRUE,
                            STRINGA_MaxChars, 63, STRINGA_TextVal, (ULONG)psk, End,
                        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Password", End,
                    End,
                End,
                CHILD_WeightedWidth, 60,
            End,
            LAYOUT_AddChild, gad[G_STATUS] = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE, GA_Text, (ULONG)msg,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, gad[G_SAVE] = ButtonObject, GA_ID, G_SAVE, GA_RelVerify, TRUE, GA_Text, (ULONG)"Sa_ve", End,
                LAYOUT_AddChild, gad[G_APPLY] = ButtonObject, GA_ID, G_APPLY, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Apply", End,
                LAYOUT_AddChild, gad[G_TEST] = ButtonObject, GA_ID, G_TEST, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Test", End,
                LAYOUT_AddChild, gad[G_SPEED] = ButtonObject, GA_ID, G_SPEED, GA_RelVerify, TRUE, GA_Text, (ULONG)"S_peed Test", End,
                LAYOUT_AddChild, gad[G_CLOSE] = ButtonObject, GA_ID, G_CLOSE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Close", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;

    if (!win || !(w = RA_OpenWindow(win))) {
        UnlockPubScreen(NULL, scr);
        if (win) DisposeObject(win);
        sf_cleanup();
        free_choosers();
        FreeListBrowserList(&iflist);
        FreeListBrowserList(&netlist);
        if (SocketBase)
            CloseLibrary(SocketBase);
        drop_port();
        return RETURN_FAIL;
    }
    UnlockPubScreen(NULL, scr);
    if (stack.kind == TS_NONE)
        status("No TCP/IP stack is running: settings can be saved, not applied.");
    else
        status(nifs ? "Pick an interface." : "No interface yet: New makes one.");
    {
        /* the one running first */
        int i, first = nifs ? 0 : -1;
        for (i = 0; i < nifs; i++)
            if (ifs[i].live && ifs[i].state == SM_Up) {
                first = i;
                break;
            }
        cur = first;
        fill_ifaces();
        show(first);
        if (stack.kind == TS_NONE)
            status("No TCP/IP stack is running: settings can be saved, not applied.");
        if (foreign()) {
            char t[120];
            snprintf(t, sizeof(t), stack.kind == TS_UAE ? "%s uses the settings of the PC." :
                     nifs ? "%s has settings of its own: Stack Options opens them." :
                     "%s is not connected. Stack Options opens its settings.", stack.name);
            status(t);
        }
    }
    GetAttr(WINDOW_SigMask, win, &sigmask);

    while (!done) {
        ULONG m;
        UWORD code;
        sig = Wait(sigmask | SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F);
        if (sig & SIGBREAKF_CTRL_C)
            break;
        if (sig & SIGBREAKF_CTRL_F) {
            WindowToFront(w);
            ActivateWindow(w);
        }
        while ((m = RA_HandleInput(win, &code)) != WMHI_LASTMSG) {
            switch (m & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW:
                done = TRUE;
                break;
            case WMHI_RAWKEY:
                if (code == 0x45)
                    done = TRUE;
                break;
            case WMHI_INTUITICK:
                /* what the interfaces do, every 3 seconds */
                if (++tick >= 30) {
                    char before[MAXIF][64];
                    int i, changed = 0, n = nifs;
                    tick = 0;
                    for (i = 0; i < nifs; i++)
                        strcpy(before[i], ifs[i].now);
                    read_live();
                    if (n != nifs) {            /* (another stack's list) */
                        changed = 1;
                        if (cur >= nifs)
                            cur = nifs - 1;
                    }
                    for (i = 0; i < nifs && i < n; i++)
                        if (strcmp(before[i], ifs[i].now))
                            changed = 1;
                    if (changed)
                        fill_ifaces();
                }
                break;
            case WMHI_GADGETUP:
                switch (m & WMHI_GADGETMASK) {
                case G_LIST:   show((int)get(G_LIST, LISTBROWSER_Selected)); break;
                case G_MODE:
                    if (cur >= 0) {
                        Iface *f = &ifs[cur];
                        f->mode = (int)get(G_MODE, CHOOSER_Selected);
                        /* to manual: start from what runs now */
                        if (f->mode == MODE_MANUAL && !f->addr[0] && f->liveaddr[0]) {
                            strcpy(f->addr, f->liveaddr);
                            strcpy(f->mask, f->livemask);
                        }
                        if (f->mode == MODE_MANUAL && !gateway[0])
                            strcpy(gateway, livegw);
                        show_addr(f);
                        ghost();
                    }
                    break;
                case G_DEVICE:
                    if (cur >= 0) {
                        ULONG d = get(G_DEVICE, CHOOSER_Selected);
                        if (d < (ULONG)ndevs) {
                            strcpy(ifs[cur].device, devnames[d]);
                            ifs[cur].wchecked = ifs[cur].wireless = FALSE;
                            ifs[cur].unit = (LONG)get(G_UNIT, INTEGER_Number);
                            check_wireless(&ifs[cur]);
                            ghost();
                        }
                    }
                    break;
                case G_NETS: {
                    LONG s = (LONG)get(G_NETS, LISTBROWSER_Selected);
                    if (s >= 0 && s < nnets) {
                        set(G_SSID, STRINGA_TextVal, (ULONG)nets[s].ssid);
                        if (nets[s].enc == 1)
                            status("WEP is old and not safe; ZorroNet sets up WPA and open networks.");
                    }
                    break;
                }
                case G_SCAN:
                    if (cur >= 0) {
                        int n;
                        lock_win();
                        status("Looking for networks...");
                        n = scan(&ifs[cur]);
                        fill_nets();
                        unlock_win();
                        status(n < 0 ? "This device cannot look for networks: type the name." :
                               n == 0 ? "No network found." : "Pick a network, type its password, then Apply.");
                    }
                    break;
                case G_NEW:    do_new(); break;
                case G_REMOVE: do_remove(); break;
                case G_SAVE:   do_save(); fill_ifaces(); break;
                case G_APPLY:  do_apply(); fill_ifaces(); break;
                case G_TEST:   do_test("TEST", "CON:40/60/560/180/ZorroNet - Test/AUTO/CLOSE/WAIT"); break;
                case G_SPEED:  do_test("SPEED", "CON:60/80/560/180/ZorroNet - Speed Test/AUTO/CLOSE/WAIT"); break;
                case G_OPTS:   do_options(); break;
                case G_CLOSE:  done = TRUE; break;
                }
                break;
            }
        }
    }
    DisposeObject(win);
    sf_cleanup();
    FreeListBrowserList(&iflist);
    FreeListBrowserList(&netlist);
    free_choosers();
    if (SocketBase)
        CloseLibrary(SocketBase);
    drop_port();
    return RETURN_OK;
}
