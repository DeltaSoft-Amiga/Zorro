/*
 * ZorroUpdate - new versions of Zorro from its releases on GitHub
 *
 * Asks api.github.com for the latest release over HTTPS (AmiSSL), fetches
 * the small package, compares its size and SHA-256 with what GitHub says,
 * and puts the programs in the place of the old ones. Runs from the Zorro
 * menus, its icon, or a Shell:
 *
 *   CHECK      only say whether there is a new version (RC 5: there is)
 *   UPDATE     install it
 *   FILE name  install a package that is here already
 *   RESTORE    the programs of before the last update
 *   AUTO       check if a week has passed; a window only if there is news
 *
 * Installing (install_files): nothing in use is touched until every new
 * file lies next to its old one as <name>.new, read back and compared, and
 * the old ones are copied to Zorro-old. Then the list of the names goes to
 * Zorro-old/swap, and each .new takes its place. Should the Amiga stop in
 * the middle, the next start of ZorroUpdate finds the list and goes on.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/checkbox.h>
#include <gadgets/fuelgauge.h>
#include <gadgets/listbrowser.h>
#include <libraries/asl.h>
#include <libraries/bsdsocket.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/asl.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/checkbox.h>
#include <proto/fuelgauge.h>
#include <proto/listbrowser.h>
#include <proto/bsdsocket.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <netdb.h>
#include <errno.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include <libraries/amisslmaster.h>
#include <libraries/amissl.h>
#include <amissl/tags.h>
#include <proto/amisslmaster.h>
#include <proto/amissl.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/x509v3.h>

#include "../zcmd/zcmd.h"
#include "unlha.h"
#include "release.h"

#define VERSION "1.0"
static const char ver[] __attribute__((used)) = "$VER: ZorroUpdate " VERSION " (24.12.2026)";

extern void __stkinit(void);        /* a stack of our own, as in ZorroNet */
void *__stkinit_ref = __stkinit;
unsigned long __stack = 65536;      /* OpenSSL's certificates need it */

struct Library *SocketBase, *AmiSSLMasterBase, *AmiSSLBase, *AmiSSLExtBase;

#ifndef API_HOST
#define API_HOST "api.github.com"
#endif
#define API_URL  "https://" API_HOST "/repos/DeltaSoft-Amiga/Zorro/releases/latest"
#define OLDDIR   "PROGDIR:Zorro-old"
#define JOURNAL  OLDDIR "/swap"
#define PACKAGE  "PROGDIR:ZorroUpdate.lha"
#define PREFS    "ENVARC:Zorro/Update.prefs"
#define MAXFILES 40

#ifdef TRACE            /* where the time goes: make EXTRA=-DTRACE ZorroUpdate */
static void tr(const char *what)
{
    static struct DateStamp a;
    struct DateStamp b;
    DateStamp(&b);
    if (!a.ds_Days) a = b;
    Printf((STRPTR)"[%ld.%02ld s] %s\n", ((b.ds_Minute - a.ds_Minute) * 3000 + b.ds_Tick - a.ds_Tick) / 50,
           ((b.ds_Minute - a.ds_Minute) * 3000 + b.ds_Tick - a.ds_Tick) % 50 * 2, (ULONG)what);
}
#else
#define tr(x)
#endif

static char err[240];               /* why the last thing did not work */
static BOOL cancel;
static char have[16] = "";          /* the version installed */
static Release rel;

/* ------------------------------------------------------------------ */
/* the window                                                          */

enum { G_HAVE = 1, G_LATEST, G_NOTES, G_GAUGE, G_STATUS, G_AUTO, G_CHECK, G_UPDATE, G_FILE, G_RESTORE, G_CLOSE, G_MAX };
static Object *win, *gad[G_MAX];
static struct Window *w;
static struct List notes;
static struct MsgPort *myport;
static ULONG winsig;
static BOOL working, quit;
static char status_text[160], have_text[60], latest_text[60];

static void set(int g, ULONG tag, ULONG val)
{
    if (win)
        SetGadgetAttrs((struct Gadget *)gad[g], w, NULL, tag, val, TAG_DONE);
}

static void status(const char *t)
{
    if (!win) {
        Printf((STRPTR)"%s\n", (ULONG)t);
        return;
    }
    snprintf(status_text, sizeof(status_text), "%s", t);
    set(G_STATUS, GA_Text, (ULONG)status_text);
}

/* during the work only Cancel is heard */
static void poll_ui(void)
{
    ULONG m;
    UWORD code;
    if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
        cancel = quit = TRUE;
    if (!w)
        return;
    while ((m = RA_HandleInput(win, &code)) != WMHI_LASTMSG)
        if ((m & WMHI_CLASSMASK) == WMHI_CLOSEWINDOW)
            cancel = quit = TRUE;
        else if (((m & WMHI_CLASSMASK) == WMHI_GADGETUP && (m & WMHI_GADGETMASK) == G_CLOSE) ||
                 ((m & WMHI_CLASSMASK) == WMHI_RAWKEY && code == 0x45))
            cancel = TRUE;
}

static void progress(ULONG done, ULONG total)
{
    static ULONG last = 999;
    ULONG p = total >= 100 ? done / (total / 100) : 0;
    if (p > 100)
        p = 100;
    if (p != last)
        set(G_GAUGE, FUELGAUGE_Level, last = p);
    poll_ui();
}

static LONG easy(const char *text, const char *buttons)
{
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"ZorroUpdate", (STRPTR)"%s", (STRPTR)buttons };
    static struct Requester r;
    LONG a;
    if (!w)                         /* from a Shell the command itself is the answer */
        return 1;
    InitRequester(&r);
    Request(&r, w);
    a = EasyRequest(w, &es, NULL, (ULONG)text);
    EndRequest(&r, w);
    return a;
}

/* ------------------------------------------------------------------ */
/* files                                                               */

static BOOL there(const char *path)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (l)
        UnLock(l);
    return l != 0;
}

/* the version in "$VER: <name> 1.52 (...)" */
static BOOL file_version(const char *path, const char *name, char *out, int len)
{
    char want[48], *buf;
    LONG n, keep = 0, wl, i;
    BOOL ok = FALSE;
    BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
    out[0] = 0;
    if (!fh)
        return FALSE;
    snprintf(want, sizeof(want), "$VER: %s ", name);
    wl = strlen(want);
    if ((buf = AllocVec(16384 + 64, MEMF_ANY))) {
        while (!ok && (n = Read(fh, buf + keep, 16384)) > 0) {
            n += keep;
            for (i = 0; i < n - wl - 16; i++)
                if (buf[i] == '$' && !memcmp(buf + i, want, wl)) {
                    int o = 0;
                    char *p = buf + i + wl;
                    while (o < len - 1 && ((*p >= '0' && *p <= '9') || *p == '.'))
                        out[o++] = *p++;
                    out[o] = 0;
                    ok = o > 0;
                    break;
                }
            keep = n < wl + 16 ? n : wl + 16;
            memmove(buf, buf + n - keep, keep);
        }
        FreeVec(buf);
    }
    Close(fh);
    return ok;
}

static ULONG free_bytes(const char *path)
{
    struct InfoData *id = AllocVec(sizeof(*id), MEMF_ANY | MEMF_CLEAR);
    ULONG n = 0;
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (id && l && Info(l, id)) {
        ULONG b = id->id_NumBlocks - id->id_NumBlocksUsed;
        n = b > 0x7fffffffUL / id->id_BytesPerBlock ? 0x7fffffffUL : b * id->id_BytesPerBlock;
    }
    if (l) UnLock(l);
    if (id) FreeVec(id);
    return n;
}

/* what was written must be on the disk before the next step */
static void flush_disk(const char *path)
{
    struct DevProc *dp = GetDeviceProc((STRPTR)path, NULL);
    if (dp) {
        DoPkt(dp->dvp_Port, ACTION_FLUSH, 0, 0, 0, 0, 0);
        FreeDeviceProc(dp);
    }
}

/* copies from to to, and reads the copy back */
static BOOL copy_file(const char *from, const char *to)
{
    UBYTE *b = AllocVec(32768, MEMF_ANY);
    BPTR in = Open((STRPTR)from, MODE_OLDFILE), out = 0;
    unsigned short c1 = 0, c2 = 0;
    BOOL ok = FALSE;
    LONG n;
    if (b && in && (out = Open((STRPTR)to, MODE_NEWFILE))) {
        ok = TRUE;
        while (ok && (n = Read(in, b, 32768)) > 0) {
            c1 = lha_crc(c1, b, n);
            ok = Write(out, b, n) == n;
        }
        ok = Close(out) && ok && n == 0;
        if (ok && (out = Open((STRPTR)to, MODE_OLDFILE))) {
            while ((n = Read(out, b, 32768)) > 0)
                c2 = lha_crc(c2, b, n);
            Close(out);
            ok = n == 0 && c1 == c2;
        } else
            ok = FALSE;
        if (!ok)
            DeleteFile((STRPTR)to);
    }
    if (in) Close(in);
    if (b) FreeVec(b);
    if (!ok)
        snprintf(err, sizeof(err), "%s could not be written. Is the disk full?", to);
    return ok;
}

/* ------------------------------------------------------------------ */
/* installing                                                          */

static struct { char target[64]; char old[40]; } files[MAXFILES];
static int nfiles;

static void new_name(int i, char *b, int len)
{
    snprintf(b, len, "%s.new", files[i].target);
}

static void drop_new(void)
{
    char b[80];
    int i;
    for (i = 0; i < nfiles; i++) {
        new_name(i, b, sizeof(b));
        DeleteFile((STRPTR)b);
    }
}

/* the .new files of the list take their places; can be done again */
static BOOL do_swap(void)
{
    char n[80];
    int i;
    BOOL ok = TRUE;
    for (i = 0; i < nfiles; i++) {
        new_name(i, n, sizeof(n));
        if (!there(n))
            continue;                   /* done before */
        SetProtection((STRPTR)files[i].target, 0);
        DeleteFile((STRPTR)files[i].target);
        if (!Rename((STRPTR)n, (STRPTR)files[i].target)) {
            snprintf(err, sizeof(err), "%s could not be replaced: a program uses it.\n"
                     "Restart the Amiga and start ZorroUpdate: it goes on from here.", files[i].target);
            ok = FALSE;
        }
    }
    if (ok) {
        flush_disk("PROGDIR:");
        DeleteFile((STRPTR)JOURNAL);
        flush_disk("PROGDIR:");
    }
    return ok;
}

/* an update that was cut short is finished: 1 = there was one, 0 = none */
static int resume(void)
{
    char line[120];
    BPTR fh = Open((STRPTR)JOURNAL, MODE_OLDFILE);
    BOOL whole = FALSE;
    if (!fh)
        return 0;
    nfiles = 0;
    while (FGets(fh, (STRPTR)line, sizeof(line) - 1)) {
        line[strcspn(line, "\n")] = 0;
        if (!strcmp(line, "end")) {
            whole = TRUE;
            break;
        }
        if (nfiles < MAXFILES && (!strncmp(line, "PROGDIR:", 8) || !strncmp(line, "C:", 2)))
            snprintf(files[nfiles++].target, sizeof(files[0].target), "%s", line);
    }
    Close(fh);
    if (!whole) {                       /* the list itself was cut: nothing has moved yet */
        drop_new();
        DeleteFile((STRPTR)JOURNAL);
        return 0;
    }
    return do_swap() ? 1 : -1;
}

/* ZorroMeter and Zorro end, and are started again after the change */
static BOOL was_zorro, was_desk, was_meter;

static BOOL port_there(const char *name)
{
    BOOL y;
    Forbid();
    y = FindPort((STRPTR)name) != NULL;
    Permit();
    return y;
}

static BOOL gone(const char *port)
{
    int i;
    for (i = 0; i < 150 && port_there(port); i++) {
        Delay(10);
        poll_ui();
    }
    return !port_there(port);
}

static void start_them(void)
{
    char cmd[300];
    int i;
    for (i = 0; i < 2; i++) {
        BPTR nil, l;
        if (i ? !was_meter : !was_zorro)
            continue;
        if (!(l = Lock((STRPTR)(i ? "PROGDIR:ZorroMeter" : "PROGDIR:Zorro"), SHARED_LOCK)))
            continue;
        cmd[0] = '"';
        if (NameFromLock(l, (STRPTR)cmd + 1, sizeof(cmd) - 16)) {
            strcat(cmd, !i && was_desk ? "\" DESKTOP" : "\"");
            nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
            if (SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, 0, SYS_Asynch, TRUE,
                           NP_StackSize, 16384, NP_CurrentDir, 0, TAG_DONE) == -1 && nil)
                Close(nil);
        }
        UnLock(l);
        if (!i && was_desk && was_meter) {      /* its widget looks for the desktop */
            int k;
            for (k = 0; k < 100 && !port_there("ZORRO.DESKTOP"); k++)
                Delay(10);
        }
    }
    was_zorro = was_desk = was_meter = FALSE;
}

static BOOL stop_them(void)
{
    char r[16];
    struct MsgPort *p;
    was_desk = port_there("ZORRO.DESKTOP");
    was_zorro = was_desk || port_there("ZORRO");
    was_meter = FALSE;
    if (was_zorro) {
        if (zrexx("JOB", r, sizeof(r)) == 0 && r[0] == '1') {
            snprintf(err, sizeof(err), "Zorro is copying or deleting files. Try again when it has finished.");
            was_zorro = FALSE;
            return FALSE;
        }
        status("Closing Zorro...");
        if (zrexx("QUIT", NULL, 0) != 0 || !gone("ZORRO") || !gone("ZORRO.DESKTOP")) {
            snprintf(err, sizeof(err), "Zorro could not be closed. Close it and try again.");
            was_zorro = FALSE;
            return FALSE;
        }
        Delay(50);                      /* its last files */
    }
    Forbid();
    if ((p = FindPort((STRPTR)"ZorroMeter"))) {
        was_meter = TRUE;
        Signal(p->mp_SigTask, SIGBREAKF_CTRL_C);
    }
    Permit();
    if (was_meter && !gone("ZorroMeter")) {
        was_meter = FALSE;              /* it stays; its file can still change */
    }
    return TRUE;
}

/* a file that is open cannot be replaced */
static BOOL in_use(void)
{
    int i;
    for (i = 0; i < nfiles; i++) {
        BPTR l;
        if (!there(files[i].target))
            continue;
        if (!(l = Lock((STRPTR)files[i].target, EXCLUSIVE_LOCK))) {
            snprintf(err, sizeof(err), "%s is in use. Close the program that has it open and try again.", files[i].target);
            return TRUE;
        }
        UnLock(l);
    }
    return FALSE;
}

/* every target has its .new: keep the old ones, then swap.
 * keep: FALSE when it is the old ones that come back */
static BOOL finish_install(BOOL keep)
{
    char b[80], p[80];
    BPTR fh;
    int i;
    BOOL ok = TRUE;

    if (in_use()) {
        drop_new();
        return FALSE;
    }
    if ((fh = CreateDir((STRPTR)OLDDIR)))
        UnLock(fh);
    if (keep) {
        status("Keeping the old version...");
        for (i = 0; ok && i < nfiles; i++) {
            snprintf(p, sizeof(p), OLDDIR "/%s", files[i].old);
            SetProtection((STRPTR)p, 0);
            DeleteFile((STRPTR)p);
            if (there(files[i].target))
                ok = copy_file(files[i].target, p);
            progress(i, nfiles);
            if (cancel) {
                snprintf(err, sizeof(err), "Stopped. Nothing was changed.");
                ok = FALSE;
            }
        }
    }
    if (ok)
        ok = stop_them();
    if (ok) {
        if ((fh = Open((STRPTR)JOURNAL, MODE_NEWFILE))) {
            ok = TRUE;
            for (i = 0; i < nfiles; i++) {
                snprintf(b, sizeof(b), "%s\n", files[i].target);
                ok = ok && FPuts(fh, (STRPTR)b) == 0;
            }
            ok = ok && FPuts(fh, (STRPTR)"end\n") == 0;
            ok = Close(fh) && ok;
        } else
            ok = FALSE;
        if (!ok) {
            DeleteFile((STRPTR)JOURNAL);
            snprintf(err, sizeof(err), "The disk of Zorro cannot be written.");
        }
    }
    if (!ok) {
        drop_new();
        start_them();
        return FALSE;
    }
    status("Putting the files in place...");
    flush_disk("PROGDIR:");
    flush_disk("C:");
    ok = do_swap();
    start_them();
    return ok;
}

/* reading the archive */
typedef struct { BPTR fh; } Arc;
static long arc_read(void *h, long pos, void *buf, long n)
{
    BPTR fh = ((Arc *)h)->fh;
    static long at = -1;
    static BPTR last;
    long r;
    if (last != fh || at != pos)
        if (Seek(fh, pos, OFFSET_BEGINNING) < 0)
            return 0;
    last = fh;
    r = Read(fh, buf, n);
    at = r > 0 ? pos + r : -1;
    return r;
}

static ULONG un_done, un_total;
typedef struct { BPTR fh; BOOL bad; } OutF;
static int out_write(void *h, const unsigned char *b, long n)
{
    OutF *o = h;
    if (Write(o->fh, (APTR)b, n) != n) {
        o->bad = TRUE;
        return 0;
    }
    progress(un_done += n, un_total);
    return !cancel;
}

static BOOL good_char(const char *s)
{
    if (!*s)
        return FALSE;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '.' || *s == '-' || *s == '_'))
            return FALSE;
    return TRUE;
}

/* where an entry of the package goes; FALSE: it stays out */
static BOOL pick(const char *name, BOOL cmds, char *target, char *old)
{
    const char *p = strchr(name, '/');
    size_t n;
    if (strncmp(name, "Zorro-", 6) || !p)
        return FALSE;
    p++;
    if (!strncmp(p, "C/", 2)) {
        if (!cmds || !good_char(p + 2) || strlen(p + 2) > 24)
            return FALSE;
        sprintf(target, "C:%s", p + 2);
        sprintf(old, "C-%s", p + 2);
        return TRUE;
    }
    if (strncmp(p, "Zorro", 5) || !good_char(p) || (n = strlen(p)) > 30 || !strcmp(p, "Zorro-Startup.info"))
        return FALSE;
    sprintf(target, "PROGDIR:%s", p);
    strcpy(old, p);
    /* icons may have been changed or moved: only the missing ones, of new programs */
    if (n > 5 && !strcmp(p + n - 5, ".info")) {
        char prog[64];
        if (there(target))
            return FALSE;
        snprintf(prog, sizeof(prog), "%.*s", (int)strlen(target) - 5, target);
        return !there(prog);
    }
    return TRUE;
}

static BOOL install_package(const char *path, char *newver)
{
    Arc a;
    LhaEntry e;
    long pos = 0;
    int r, i;
    ULONG need = 0;
    BOOL cmds = there("C:zopen") || there("C:zdel") || there("C:zsel"), prog = FALSE, ok = TRUE;
    static long at[MAXFILES];
    char b[80];

    newver[0] = 0;
    if (!(a.fh = Open((STRPTR)path, MODE_OLDFILE))) {
        snprintf(err, sizeof(err), "The package cannot be opened.");
        return FALSE;
    }
    status("Unpacking...");
    nfiles = 0;
    un_done = un_total = 0;
    while ((r = lha_entry(arc_read, &a, pos, &e)) > 0) {
        if (nfiles < MAXFILES && e.osize && pick(e.name, cmds, files[nfiles].target, files[nfiles].old)) {
            if (!strcmp(files[nfiles].old, "Zorro"))
                prog = TRUE;
            at[nfiles++] = pos;
            un_total += e.osize;
        }
        pos = e.next;
    }
    if (r < 0 || !prog) {
        snprintf(err, sizeof(err), r < 0 ? "The package is damaged." : "This is no package of Zorro.");
        ok = FALSE;
    }
    need = un_total * 2 + 65536;        /* the new ones, and the old ones kept */
    if (ok && free_bytes("PROGDIR:") < need) {
        snprintf(err, sizeof(err), "The disk of Zorro needs %lu KB free for this.", (unsigned long)need / 1024);
        ok = FALSE;
    }
    if (ok && in_use())                 /* now, and not after the unpacking */
        ok = FALSE;
    for (i = 0; ok && i < nfiles; i++) {
        OutF o;
        const char *x;
        new_name(i, b, sizeof(b));
        o.bad = FALSE;
        if (lha_entry(arc_read, &a, at[i], &e) != 1 || !(o.fh = Open((STRPTR)b, MODE_NEWFILE))) {
            snprintf(err, sizeof(err), "%s cannot be written.", b);
            ok = FALSE;
            break;
        }
        x = lha_unpack(arc_read, &a, &e, out_write, &o);
        if (!Close(o.fh))
            o.bad = TRUE;
        if (cancel)
            snprintf(err, sizeof(err), "Stopped. Nothing was changed.");
        else if (o.bad)
            snprintf(err, sizeof(err), "%s could not be written. Is the disk full?", b);
        else if (x)
            snprintf(err, sizeof(err), "%s: %s.", e.name, x);
        else {
            /* read it back */
            UBYTE *t = AllocVec(32768, MEMF_ANY);
            unsigned short c = 0;
            LONG n = -1;
            BPTR fh = t ? Open((STRPTR)b, MODE_OLDFILE) : 0;
            if (fh) {
                while ((n = Read(fh, t, 32768)) > 0)
                    c = lha_crc(c, t, n);
                Close(fh);
            }
            if (t) FreeVec(t);
            if (n == 0 && c == e.crc)
                continue;
            snprintf(err, sizeof(err), "%s was not written right.", b);
        }
        ok = FALSE;
    }
    Close(a.fh);
    if (ok && !file_version("PROGDIR:Zorro.new", "Zorro", newver, 16)) {
        snprintf(err, sizeof(err), "This is no package of Zorro.");
        ok = FALSE;
    }
    if (!ok) {
        drop_new();
        return FALSE;
    }
    return finish_install(TRUE);
}

/* the old programs, from Zorro-old */
static BOOL restore_old(void)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)OLDDIR, SHARED_LOCK);
    BOOL ok = TRUE;
    char b[80], from[80];
    int i;
    nfiles = 0;
    if (l && fib && Examine(l, fib))
        while (nfiles < MAXFILES && ExNext(l, fib)) {
            char *n = (char *)fib->fib_FileName;
            if (fib->fib_DirEntryType > 0 || strlen(n) > 30 || (strncmp(n, "Zorro", 5) && strncmp(n, "C-", 2)))
                continue;
            strcpy(files[nfiles].old, n);
            sprintf(files[nfiles++].target, !strncmp(n, "C-", 2) ? "C:%s" : "PROGDIR:%s", !strncmp(n, "C-", 2) ? n + 2 : n);
        }
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    if (!nfiles) {
        snprintf(err, sizeof(err), "There is no older version here: Zorro-old is missing or empty.");
        return FALSE;
    }
    status("Bringing back the old version...");
    for (i = 0; ok && i < nfiles; i++) {
        snprintf(from, sizeof(from), OLDDIR "/%s", files[i].old);
        new_name(i, b, sizeof(b));
        ok = copy_file(from, b);
        progress(i + 1, nfiles);
        if (ok && cancel) {
            snprintf(err, sizeof(err), "Stopped. Nothing was changed.");
            ok = FALSE;
        }
    }
    if (!ok) {
        drop_new();
        return FALSE;
    }
    return finish_install(FALSE);
}

/* ------------------------------------------------------------------ */
/* HTTPS                                                               */

/* GitHub waits 10 seconds for the request, and a 68020 may need longer than
 * that to check a certificate. So the request goes out first (there is
 * nothing secret in it) and trusted() checks the certificate then: before
 * one byte of the answer is read.
 * And github.com hangs up when a slow handshake ends and no request is there
 * yet: the last part of the handshake and the request must come in one
 * packet. So what goes out is collected in memory (Conn.out) and sent by
 * send_out(). */
static SSL_CTX *ctx;

static int later(X509_STORE_CTX *c, void *arg)
{
    return 1;
}

static BOOL net_open(void)
{
    if (!SocketBase && !(SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 3))) {
        snprintf(err, sizeof(err), "No TCP/IP stack is running: connect to the Internet first.");
        return FALSE;
    }
    if (!AmiSSLBase) {
        if (!(AmiSSLMasterBase = OpenLibrary((STRPTR)"amisslmaster.library", AMISSLMASTER_MIN_VERSION)) ||
            OpenAmiSSLTags(AMISSL_CURRENT_VERSION,
                           AmiSSL_UsesOpenSSLStructs, TRUE,
                           AmiSSL_InitAmiSSL, TRUE,
                           AmiSSL_GetAmiSSLBase, (ULONG)&AmiSSLBase,
                           AmiSSL_GetAmiSSLExtBase, (ULONG)&AmiSSLExtBase,
                           AmiSSL_SocketBase, (ULONG)SocketBase,
                           AmiSSL_ErrNoPtr, (ULONG)&errno,
                           TAG_DONE) != 0) {
            AmiSSLBase = NULL;
            snprintf(err, sizeof(err), "AmiSSL 5 is needed for the secure connection; it is in the full "
                     "package of Zorro. Or fetch the small package yourself and use From File.");
            return FALSE;
        }
    }
    if (!ctx) {
        if (!(ctx = SSL_CTX_new(TLS_client_method()))) {
            snprintf(err, sizeof(err), "Not enough memory for the secure connection.");
            return FALSE;
        }
        SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
        SSL_CTX_set_default_verify_paths(ctx);
        SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
        SSL_CTX_set_cert_verify_callback(ctx, later, NULL);
        /* certificates with RSA: checked in a small part of the time */
        SSL_CTX_set1_sigalgs_list(ctx, "RSA-PSS+SHA256:RSA+SHA256:RSA-PSS+SHA384:RSA+SHA384:RSA-PSS+SHA512:RSA+SHA512:"
                                  "ECDSA+SHA256:ECDSA+SHA384");
        /* the ones a 68k does fastest come first */
        SSL_CTX_set_ciphersuites(ctx, "TLS_CHACHA20_POLY1305_SHA256:TLS_AES_128_GCM_SHA256:TLS_AES_256_GCM_SHA384");
        SSL_CTX_set1_groups_list(ctx, "X25519:P-256");
    }
    return TRUE;
}

static void net_close(void)
{
    if (ctx)
        SSL_CTX_free(ctx);
    ctx = NULL;
    if (AmiSSLBase)
        CloseAmiSSL();
    AmiSSLBase = NULL;
    if (AmiSSLMasterBase)
        CloseLibrary(AmiSSLMasterBase);
    AmiSSLMasterBase = NULL;
    if (SocketBase)
        CloseLibrary(SocketBase);
    SocketBase = NULL;
}

/* waits until s can be read or written; Cancel is heard meanwhile */
static BOOL wait_io(LONG s, BOOL write)
{
    int secs = 0;
    while (secs < 60) {
        fd_set f;
        struct timeval tv;
        ULONG sig = winsig | SIGBREAKF_CTRL_C;
        LONG r;
        FD_ZERO(&f);
        FD_SET(s, &f);
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        r = WaitSelect(s + 1, write ? NULL : &f, write ? &f : NULL, NULL, (APTR)&tv, &sig);
        if (sig & SIGBREAKF_CTRL_C)
            cancel = quit = TRUE;
        poll_ui();
        if (cancel) {
            snprintf(err, sizeof(err), "Stopped.");
            return FALSE;
        }
        if (r > 0)
            return TRUE;
        if (r == 0)
            secs++;
        else if (Errno() != EINTR)
            break;
    }
    snprintf(err, sizeof(err), "The server does not answer.");
    return FALSE;
}

/* the packages come from these only */
static BOOL good_host(const char *h)
{
    static const char tail[] = ".githubusercontent.com";
    size_t n = strlen(h), t = sizeof(tail) - 1;
    return !strcmp(h, API_HOST) || !strcmp(h, "github.com") || (n > t && !strcmp(h + n - t, tail));
}

typedef struct { LONG s; SSL *ssl; BIO *out; } Conn;

static void hang_up(Conn *c)
{
    if (c->ssl)
        SSL_free(c->ssl);
    if (c->s >= 0)
        CloseSocket(c->s);
    c->ssl = NULL;
    c->s = -1;
}

#ifdef TRACE
static void tr_state(const SSL *s, int where, int ret)
{
    if (where & SSL_CB_LOOP) tr(SSL_state_string_long(s));
    if (where & SSL_CB_ALERT) tr(SSL_alert_desc_string_long(ret));
}
#endif

static BOOL send_out(Conn *c)
{
    char *p;
    LONG n = BIO_get_mem_data(c->out, &p), o = 0;
    while (o < n) {
        LONG r = send(c->s, p + o, n - o, 0);
        if (r > 0)
            o += r;
        else if (Errno() != EAGAIN && Errno() != EINTR) {
            snprintf(err, sizeof(err), "The connection broke.");
            return FALSE;
        } else if (!wait_io(c->s, TRUE))
            return FALSE;
    }
    if (n > 0)
        (void)BIO_reset(c->out);
    return TRUE;
}

static BOOL dial(Conn *c, const char *host)
{
    struct hostent *he;
    struct sockaddr_in a;
    LONG on = 1, r;

    c->ssl = NULL;
    c->s = -1;
    if (!(he = gethostbyname((STRPTR)host))) {
        snprintf(err, sizeof(err), "%s was not found: is the Amiga connected to the Internet?", host);
        return FALSE;
    }
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(443);
    memcpy(&a.sin_addr, he->h_addr, 4);
    if ((c->s = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        snprintf(err, sizeof(err), "No connection can be made.");
        return FALSE;
    }
    IoctlSocket(c->s, FIONBIO, (APTR)&on);
    if (connect(c->s, (struct sockaddr *)&a, sizeof(a)) < 0) {
        LONG e = 0, el = sizeof(e);
        if (Errno() != EINPROGRESS || !wait_io(c->s, TRUE)) {
            if (!cancel)
                snprintf(err, sizeof(err), "%s does not answer.", host);
            return FALSE;
        }
        if (getsockopt(c->s, SOL_SOCKET, SO_ERROR, &e, (APTR)&el) == 0 && e) {
            snprintf(err, sizeof(err), "%s does not take the connection.", host);
            return FALSE;
        }
    }
    tr("connected");
    if (!(c->ssl = SSL_new(ctx)) || !SSL_set_rfd(c->ssl, c->s) || !(c->out = BIO_new(BIO_s_mem()))) {
        snprintf(err, sizeof(err), "Not enough memory for the secure connection.");
        return FALSE;
    }
    SSL_set0_wbio(c->ssl, c->out);      /* goes with ssl */
    SSL_set_tlsext_host_name(c->ssl, host);
    ERR_clear_error();
#ifdef TRACE
    SSL_set_info_callback(c->ssl, tr_state);
#endif
    while ((r = SSL_connect(c->ssl)) != 1) {
        int e = SSL_get_error(c->ssl, r);
        if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) {
            if (!send_out(c) || !wait_io(c->s, e == SSL_ERROR_WANT_WRITE))
                return FALSE;
            continue;
        }
        snprintf(err, sizeof(err), "The secure connection to %s failed.", host);
        return FALSE;
    }
    tr("secure");
    tr(SSL_get_version(c->ssl));
    tr(SSL_get_cipher_name(c->ssl));
    return TRUE;
}

/* is it really host, by a certificate that leads to one of AmiSSL:Certs? */
static BOOL trusted(Conn *c, const char *host)
{
    X509 *x = SSL_get1_peer_certificate(c->ssl);
    X509_STORE_CTX *sc = X509_STORE_CTX_new();
    BOOL ok = FALSE;
    long v = X509_V_ERR_UNSPECIFIED;
    if (x && sc && X509_STORE_CTX_init(sc, SSL_CTX_get_cert_store(ctx), x, SSL_get_peer_cert_chain(c->ssl)) &&
        X509_STORE_CTX_set_default(sc, "ssl_server") &&
        X509_VERIFY_PARAM_set1_host(X509_STORE_CTX_get0_param(sc), host, 0)) {
        ok = X509_verify_cert(sc) == 1;
        v = X509_STORE_CTX_get_error(sc);
        ok = ok && v == X509_V_OK;
    }
    if (sc) X509_STORE_CTX_free(sc);
    if (x) X509_free(x);
    tr("certificate checked");
    if (ok)
        return TRUE;
    if (v == X509_V_ERR_CERT_NOT_YET_VALID || v == X509_V_ERR_CERT_HAS_EXPIRED)
        snprintf(err, sizeof(err), "The certificate of %s is not valid today: is the date of the Amiga right?", host);
    else if (v == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY || v == X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN)
        snprintf(err, sizeof(err), "The certificate of %s cannot be checked: AmiSSL:Certs is missing or old.", host);
    else
        snprintf(err, sizeof(err), "%s does not prove who it is (%s).", host, X509_verify_cert_error_string(v));
    return FALSE;
}

static LONG ssl_read(Conn *c, char *b, LONG n)          /* 0 = end, -1 = error */
{
    for (;;) {
        LONG r = SSL_read(c->ssl, b, n);
        int e;
        if (r > 0)
            return r;
        e = SSL_get_error(c->ssl, r);
        if (e == SSL_ERROR_ZERO_RETURN)
            return 0;
        if (e != SSL_ERROR_WANT_READ && e != SSL_ERROR_WANT_WRITE) {
            tr("read failed");
            snprintf(err, sizeof(err), "The connection broke.");
            return -1;
        }
        if (!send_out(c) || !wait_io(c->s, e == SSL_ERROR_WANT_WRITE))
            return -1;
    }
}

/* GET url: into mem (at most size - 1 bytes, a 0 after them), or into the
 * file fh, from byte from on. Returns how many bytes there are now; when a
 * connection breaks that is less than size, and err says why */
static LONG get_part(const char *url0, char *mem, BPTR fh, ULONG size, LONG from, EVP_MD_CTX *md)
{
    static char url[1536], req[1800], b[8192];
    char host[128], range[48] = "";
    Conn c;
    int hops, code;
    LONG n, total = -1;

    err[0] = 0;
    if (from)
        snprintf(range, sizeof(range), "Range: bytes=%ld-\r\n", (long)from);
    snprintf(url, sizeof(url), "%s", url0);
    for (hops = 0; hops < 5; hops++) {
        char *p, *body = NULL;
        LONG got = 0;
        if (strncmp(url, "https://", 8) || !(p = strchr(url + 8, '/')) || p - url - 8 >= (LONG)sizeof(host)) {
            snprintf(err, sizeof(err), "GitHub answered with an address that is not understood.");
            return -1;
        }
        memcpy(host, url + 8, p - url - 8);
        host[p - url - 8] = 0;
        if (!good_host(host)) {
            snprintf(err, sizeof(err), "GitHub sends to %s, which is not trusted.", host);
            return -1;
        }
        if (!dial(&c, host))
            goto fail;
        n = snprintf(req, sizeof(req), "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: ZorroUpdate/" VERSION
                     "\r\nAccept: %s\r\n%sConnection: close\r\n\r\n", p, host,
                     mem ? "application/vnd.github+json" : "*/*", range);
        {
            /* into memory: all of it, at once */
            if (SSL_write(c.ssl, req, n) != n) {
                snprintf(err, sizeof(err), "The connection broke.");
                goto fail;
            }
            if (!send_out(&c))
                goto fail;
        }
        tr("asked");
        if (!trusted(&c, host))
            goto fail;
        while (!body) {
            if (got >= (LONG)sizeof(b) - 1) {
                snprintf(err, sizeof(err), "GitHub's answer is not understood.");
                goto fail;
            }
            if ((n = ssl_read(&c, b + got, sizeof(b) - 1 - got)) <= 0) {
                if (n == 0)
                    snprintf(err, sizeof(err), "The connection broke.");
                goto fail;
            }
            got += n;
            b[got] = 0;
            tr(b);
            body = strstr(b, "\r\n\r\n");
        }
        *body = 0;
        body += 4;
        code = strncmp(b, "HTTP/1.", 7) || strlen(b) < 12 ? 0 : atoi(b + 9);
        if (code >= 301 && code <= 308) {
            for (p = strstr(b, "\r\n"); p; p = strstr(p + 2, "\r\n"))
                if (!Strnicmp((STRPTR)p + 2, (STRPTR)"location:", 9)) {
                    char *q = p + 11;
                    while (*q == ' ')
                        q++;
                    n = strcspn(q, "\r\n");
                    if (n < (LONG)sizeof(url)) {
                        memcpy(url, q, n);
                        url[n] = 0;
                        break;
                    }
                }
            hang_up(&c);
            if (!p) {
                snprintf(err, sizeof(err), "GitHub's answer is not understood.");
                return -1;
            }
            continue;
        }
        if (code != (from ? 206 : 200)) {
            if (code == 403 || code == 429)
                snprintf(err, sizeof(err), "GitHub has had too many questions from here. Try again in an hour.");
            else
                snprintf(err, sizeof(err), "GitHub answered with error %d.", code);
            goto fail;
        }
        tr("answer");
        {
            total = from;
            n = b + got - body;
            memmove(b, body, n);
            if (n == 0)                 /* the head came alone */
                n = ssl_read(&c, b, sizeof(b));
            while (n > 0) {
                if (total + n > (LONG)size - (mem ? 1 : 0)) {
                    snprintf(err, sizeof(err), "GitHub sent more than it said.");
                    hang_up(&c);
                    return -1;
                }
                if (mem)
                    memcpy(mem + total, b, n);
                else if (Write(fh, b, n) != n) {
                    snprintf(err, sizeof(err), "The disk of Zorro is full or cannot be written.");
                    hang_up(&c);
                    return -1;
                } else {
                    EVP_DigestUpdate(md, b, n);
                    progress(total + n, size);
                }
                total += n;
                n = ssl_read(&c, b, sizeof(b));
                /* some servers just hang up at the end */
                if (n < 0 && fh && total == (LONG)size && !cancel)
                    n = 0;
            }
            hang_up(&c);
            if (n < 0 && !fh)
                return -1;
            if (mem)
                mem[total] = 0;
            else if (total != (LONG)size && err[0] == 0)
                snprintf(err, sizeof(err), "The package did not come whole. Try again.");
        }
        return total;
    }
    snprintf(err, sizeof(err), "GitHub's answer is not understood.");
    return -1;
fail:
    hang_up(&c);
    return -1;
}

static LONG https_get(const char *url, char *mem, BPTR fh, ULONG size, char *sha)
{
    EVP_MD_CTX *md = NULL;
    LONG n = -1, have_now = 0;
    int tries;
    if (!net_open())
        return -1;
    if (mem)
        return get_part(url, mem, 0, size, 0, NULL);
    if (!(md = EVP_MD_CTX_new()) || !EVP_DigestInit_ex(md, EVP_sha256(), NULL))
        snprintf(err, sizeof(err), "Not enough memory.");
    else
        /* a line that breaks: go on from there, as long as something comes */
        for (tries = 0; tries < 4 && !cancel; tries++) {
            if ((n = get_part(url, NULL, fh, size, have_now, md)) < 0 || n == (LONG)size)
                break;
            if (n > have_now)
                tries = 0;
            have_now = n;
            status("The connection broke; going on from there...");
        }
    if (n == (LONG)size) {
        unsigned char d[EVP_MAX_MD_SIZE];
        unsigned int dl = 0, i;
        EVP_DigestFinal_ex(md, d, &dl);
        for (i = 0; i < dl && i < 32; i++)
            snprintf(sha + i * 2, 3, "%02x", d[i]);    /* amiga.lib's sprintf has %x of 16 bits */
    } else
        n = -1;
    if (md)
        EVP_MD_CTX_free(md);
    return n;
}

/* ------------------------------------------------------------------ */
/* the work                                                            */

static BOOL newer(void)
{
    return rel.version[0] && version_num(rel.version) > version_num(have);
}

#define ANSWER 131072
static BOOL ask_github(void)
{
    char *j = AllocVec(ANSWER, MEMF_ANY);
    BOOL ok = FALSE;
    if (!j) {
        snprintf(err, sizeof(err), "Not enough memory.");
        return FALSE;
    }
    status("Asking GitHub... (a 68020 needs a while for the secure connection)");
    if (https_get(API_URL, j, 0, ANSWER, NULL) >= 0) {
        Release r;
        if (release_parse(j, &r)) {
            free(rel.notes);
            rel = r;
            ok = TRUE;
        } else
            snprintf(err, sizeof(err), "GitHub's answer is not understood.");
    }
    FreeVec(j);
    return ok;
}

static BOOL fetch_and_install(char *newver)
{
    char sha[65] = "";
    BPTR fh;
    LONG n;
    BOOL ok;
    if (!rel.sha256[0]) {
        snprintf(err, sizeof(err), "GitHub gives no checksum for this package, so it is not used.");
        return FALSE;
    }
    if (rel.size > 32UL << 20 || free_bytes("PROGDIR:") < rel.size + 65536) {
        snprintf(err, sizeof(err), "The disk of Zorro is too full for the package.");
        return FALSE;
    }
    if (!(fh = Open((STRPTR)PACKAGE, MODE_NEWFILE))) {
        snprintf(err, sizeof(err), "The drawer of Zorro cannot be written.");
        return FALSE;
    }
    status("Fetching the package...");
    n = https_get(rel.url, NULL, fh, rel.size, sha);
    ok = Close(fh) && n >= 0;
    if (ok && Stricmp((STRPTR)sha, (STRPTR)rel.sha256)) {
        snprintf(err, sizeof(err), "The package is not the one GitHub describes (SHA-256). It was thrown away.");
        ok = FALSE;
    }
    if (ok)
        ok = install_package(PACKAGE, newver);
    DeleteFile((STRPTR)PACKAGE);
    return ok;
}

/* ------------------------------------------------------------------ */
/* once a week                                                         */

static BOOL autocheck;
static LONG lastday;

static LONG today(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return ds.ds_Days;
}

static void prefs_load(void)
{
    char line[64];
    BPTR fh = Open((STRPTR)PREFS, MODE_OLDFILE);
    if (!fh)
        return;
    while (FGets(fh, (STRPTR)line, sizeof(line) - 1)) {
        if (!strncmp(line, "auto=", 5))
            autocheck = line[5] == '1';
        else if (!strncmp(line, "last=", 5))
            lastday = atol(line + 5);
    }
    Close(fh);
}

static void prefs_save(void)
{
    BPTR fh = CreateDir((STRPTR)"ENVARC:Zorro");
    if (fh)
        UnLock(fh);
    if ((fh = Open((STRPTR)PREFS, MODE_NEWFILE))) {
        FPrintf(fh, (STRPTR)"auto=%ld\nlast=%ld\n", (LONG)autocheck, lastday);
        Close(fh);
    }
}

static BOOL check(void)
{
    if (!ask_github())
        return FALSE;
    lastday = today();
    if (autocheck)
        prefs_save();
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* the window's work                                                   */

static void show_versions(void)
{
    file_version("PROGDIR:Zorro", "Zorro", have, sizeof(have));
    snprintf(have_text, sizeof(have_text), have[0] ? "Installed: Zorro %s" : "Zorro is not in this drawer", have);
    if (rel.version[0])
        snprintf(latest_text, sizeof(latest_text), "Latest: Zorro %s", rel.version);
    set(G_HAVE, GA_Text, (ULONG)have_text);
    set(G_LATEST, GA_Text, (ULONG)latest_text);
}

/* the news, in lines that fit */
static void show_notes(void)
{
    const char *p = rel.notes ? rel.notes : "";
    int width = 64;
    if (w && w->RPort->TxWidth)
        width = (w->Width - 60) / w->RPort->TxWidth;
    if (width < 20) width = 20;
    if (width > 120) width = 120;
    set(G_NOTES, LISTBROWSER_Labels, ~0UL);
    FreeListBrowserList(&notes);
    while (*p) {
        char line[128];
        int n = strcspn(p, "\n"), take = n;
        struct Node *nd;
        if (n > width) {
            for (take = width; take > 0 && p[take] != ' '; take--)
                ;
            if (!take)
                take = width;
        }
        snprintf(line, sizeof(line), "%.*s", take, p);
        p += take;
        while (*p == ' ')
            p++;
        if (take == n && *p == '\n')
            p++;
        if ((nd = AllocListBrowserNode(1, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)line, TAG_DONE)))
            AddTail(&notes, nd);
    }
    set(G_NOTES, LISTBROWSER_Labels, (ULONG)&notes);
}

static void buttons(void)
{
    set(G_CHECK, GA_Disabled, working);
    set(G_UPDATE, GA_Disabled, working || !newer());
    set(G_FILE, GA_Disabled, working || !have[0]);
    set(G_RESTORE, GA_Disabled, working || !there(OLDDIR "/Zorro"));
    set(G_AUTO, GA_Disabled, working);
    set(G_CLOSE, GA_Text, (ULONG)(working ? "_Cancel" : "_Close"));
}

static void begin(void)
{
    working = TRUE;
    cancel = FALSE;
    err[0] = 0;
    buttons();
}

static void end(BOOL ok, const char *good)
{
    working = FALSE;
    set(G_GAUGE, FUELGAUGE_Level, 0);
    show_versions();
    buttons();
    if (ok)
        status(good);
    else {
        status(cancel ? "Stopped. Nothing was changed." : "That did not work.");
        if (!cancel) {
            char t[300];
            int i, col = 0;
            snprintf(t, sizeof(t), "%s", err);
            for (i = 0; t[i]; i++, col++)       /* lines that fit in 640 */
                if (t[i] == '\n')
                    col = 0;
                else if (t[i] == ' ' && col > 48) {
                    t[i] = '\n';
                    col = 0;
                }
            easy(t, "OK");
        }
    }
}

static void do_check(void)
{
    char t[120];
    BOOL ok;
    begin();
    ok = check();
    if (ok)
        show_notes();
    if (newer())
        snprintf(t, sizeof(t), "Zorro %s is here. Update installs it (%lu KB to fetch).", rel.version, rel.size / 1024);
    else
        snprintf(t, sizeof(t), "You have the latest version.");
    end(ok, t);
}

static void do_update(const char *file)
{
    char t[260], nv[16];
    BOOL ok;
    if (!file)
        snprintf(t, sizeof(t), "Update Zorro %s to %s?\n\nZorro closes and opens again. Its settings stay;\n"
                 "the old programs are kept in Zorro-old.", have, rel.version);
    else
        snprintf(t, sizeof(t), "Install Zorro from this package?\n%.100s\n\nZorro closes and opens again. Its settings stay;\n"
                 "the old programs are kept in Zorro-old.", file);
    if (easy(t, "Update|Cancel") != 1)
        return;
    begin();
    ok = file ? install_package(file, nv) : fetch_and_install(nv);
    snprintf(t, sizeof(t), "Zorro %s is installed.", nv);
    end(ok, t);
}

static void do_restore(void)
{
    char t[200], v[16];
    BOOL ok;
    if (!file_version(OLDDIR "/Zorro", "Zorro", v, sizeof(v)))
        strcpy(v, "?");
    snprintf(t, sizeof(t), "Go back to Zorro %s?\n\nZorro closes and opens again. Its settings stay.", v);
    if (easy(t, "Go Back|Cancel") != 1)
        return;
    begin();
    ok = restore_old();
    snprintf(t, sizeof(t), "Zorro %s is back.", v);
    end(ok, t);
}

static void do_file(void)
{
    struct FileRequester *fr;
    char path[256];
    if (!(fr = AllocAslRequestTags(ASL_FileRequest, ASLFR_Window, (ULONG)w, ASLFR_SleepWindow, TRUE,
                                   ASLFR_TitleText, (ULONG)"A package of Zorro (Zorro-x.xx.lha)",
                                   ASLFR_DoPatterns, TRUE, ASLFR_InitialPattern, (ULONG)"Zorro-#?.lha",
                                   ASLFR_InitialDrawer, (ULONG)"RAM:", TAG_DONE)))
        return;
    path[0] = 0;
    if (AslRequest(fr, NULL) && fr->fr_File[0]) {
        snprintf(path, sizeof(path), "%s", (char *)fr->fr_Drawer);
        AddPart((STRPTR)path, fr->fr_File, sizeof(path));
    }
    FreeAslRequest(fr);
    if (path[0])
        do_update(path);
}

static BOOL open_window(void)
{
    struct Screen *scr = LockPubScreen(NULL);
    if (!scr)
        return FALSE;
    NewList(&notes);
    strcpy(latest_text, "Latest: not asked yet");
    win = WindowObject,
        WA_Title, (ULONG)"ZorroUpdate",
        WA_PubScreen, (ULONG)scr,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Width, scr->Width < 640 ? scr->Width : 600,
        WA_Height, scr->Height < 300 ? scr->Height - 20 : 300,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, gad[G_HAVE] = ButtonObject, GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE,
                    BUTTON_Transparent, TRUE, BUTTON_Justification, BCJ_LEFT, GA_Text, (ULONG)have_text, End,
                LAYOUT_AddChild, gad[G_LATEST] = ButtonObject, GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE,
                    BUTTON_Transparent, TRUE, BUTTON_Justification, BCJ_LEFT, GA_Text, (ULONG)latest_text, End,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gad[G_NOTES] = ListBrowserObject, GA_ID, G_NOTES, GA_ReadOnly, FALSE,
                LISTBROWSER_Labels, (ULONG)&notes, LISTBROWSER_ShowSelected, FALSE,
                LISTBROWSER_HorizontalProp, FALSE,
            End,
            LAYOUT_AddChild, gad[G_GAUGE] = FuelGaugeObject, FUELGAUGE_Min, 0, FUELGAUGE_Max, 100, FUELGAUGE_Level, 0,
                FUELGAUGE_Percent, FALSE, FUELGAUGE_Ticks, 0, End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gad[G_STATUS] = ButtonObject, GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE,
                BUTTON_Transparent, TRUE, BUTTON_Justification, BCJ_LEFT, GA_Text, (ULONG)status_text, End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gad[G_AUTO] = CheckBoxObject, GA_ID, G_AUTO, GA_RelVerify, TRUE,
                GA_Selected, autocheck, GA_Text, (ULONG)"_Look for a new version every week when Zorro starts", End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, gad[G_CHECK] = ButtonObject, GA_ID, G_CHECK, GA_RelVerify, TRUE, GA_Text, (ULONG)"Check _Now", End,
                LAYOUT_AddChild, gad[G_UPDATE] = ButtonObject, GA_ID, G_UPDATE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Update...", End,
                LAYOUT_AddChild, gad[G_FILE] = ButtonObject, GA_ID, G_FILE, GA_RelVerify, TRUE, GA_Text, (ULONG)"From _File...", End,
                LAYOUT_AddChild, gad[G_RESTORE] = ButtonObject, GA_ID, G_RESTORE, GA_RelVerify, TRUE, GA_Text, (ULONG)"Go _Back...", End,
                LAYOUT_AddChild, gad[G_CLOSE] = ButtonObject, GA_ID, G_CLOSE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Close", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (win && (w = RA_OpenWindow(win)))
        GetAttr(WINDOW_SigMask, win, &winsig);
    else if (win) {
        DisposeObject(win);
        win = NULL;
    }
    UnlockPubScreen(NULL, scr);
    return win != NULL;
}

static void run_window(void)
{
    while (!quit) {
        ULONG m, sig = Wait(winsig | SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F);
        int todo = 0;
        UWORD code;
        if (sig & SIGBREAKF_CTRL_C)
            break;
        if (sig & SIGBREAKF_CTRL_F) {
            WindowToFront(w);
            ActivateWindow(w);
        }
        while ((m = RA_HandleInput(win, &code)) != WMHI_LASTMSG)
            switch (m & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW: quit = TRUE; break;
            case WMHI_RAWKEY:      if (code == 0x45) quit = TRUE; break;
            case WMHI_GADGETUP:    todo = m & WMHI_GADGETMASK; break;
            }
        switch (todo) {                 /* outside of the input loop: they have one too */
        case G_CHECK:   do_check(); break;
        case G_UPDATE:  if (newer()) do_update(NULL); break;
        case G_FILE:    do_file(); break;
        case G_RESTORE: do_restore(); break;
        case G_AUTO: {
            ULONG on = 0;
            GetAttr(GA_Selected, gad[G_AUTO], &on);
            autocheck = on != 0;
            prefs_save();
            break;
        }
        case G_CLOSE:   quit = TRUE; break;
        }
    }
    DisposeObject(win);
    win = NULL;
    w = NULL;
    FreeListBrowserList(&notes);
}

/* ------------------------------------------------------------------ */

static LONG from_shell(LONG *arg)
{
    char nv[16];
    BOOL ok;
    if (arg[2])
        ok = install_package((char *)arg[2], nv);
    else if (arg[3])
        ok = restore_old() && file_version("PROGDIR:Zorro", "Zorro", nv, sizeof(nv));
    else {
        if (!check()) {
            Printf((STRPTR)"%s\n", (ULONG)err);
            return RETURN_ERROR;
        }
        Printf((STRPTR)"Installed: %s\nLatest: %s\n", (ULONG)(have[0] ? have : "-"), (ULONG)rel.version);
        if (arg[0])
            return newer() ? RETURN_WARN : RETURN_OK;
        if (!newer())
            return RETURN_OK;
        ok = fetch_and_install(nv);
    }
    if (ok)
        Printf((STRPTR)"Zorro %s is installed.\n", (ULONG)nv);
    else
        Printf((STRPTR)"%s\n", (ULONG)err);
    return ok ? RETURN_OK : RETURN_ERROR;
}

int main(int argc, char **argv)
{
    LONG arg[5] = { 0, 0, 0, 0, 0 };
    struct RDArgs *rd = NULL;
    struct MsgPort *other;
    LONG rc = RETURN_OK;
    int r;

    if (argc && !(rd = ReadArgs((STRPTR)"CHECK/S,UPDATE/S,FILE/K,RESTORE/S,AUTO/S", arg, NULL))) {
        PrintFault(IoErr(), (STRPTR)"ZorroUpdate");
        return RETURN_FAIL;
    }
    /* one at a time; a second start shows the first */
    Forbid();
    if ((other = FindPort((STRPTR)"ZORROUPDATE")))
        Signal(other->mp_SigTask, SIGBREAKF_CTRL_F);
    else if ((myport = CreateMsgPort())) {
        myport->mp_Node.ln_Name = (char *)"ZORROUPDATE";
        AddPort(myport);
    }
    Permit();
    if (other || !myport) {
        if (rd) FreeArgs(rd);
        return RETURN_WARN;
    }
    prefs_load();
    r = resume();
    if (!file_version("PROGDIR:Zorro", "Zorro", have, sizeof(have)))
        have[0] = 0;

    if (arg[0] || arg[1] || arg[2] || arg[3]) {
        if (r)
            Printf((STRPTR)"%s\n", (ULONG)(r > 0 ? "The last update had been cut short; it is finished now." : err));
        rc = r < 0 ? RETURN_ERROR : from_shell(arg);
    } else {
        BOOL show = TRUE;
        if (arg[4]) {
            /* every week: quiet, unless there is news */
            BPTR nil = Open((STRPTR)"NIL:", MODE_NEWFILE), old = SelectOutput(nil);
            LONG d = today() - lastday;
            int k;
            show = FALSE;
            if (autocheck && (d >= 7 || d < 0))
                for (k = 0; k < 3 && !quit && !show; k++) {
                    int i;              /* the network may still be starting */
                    for (i = 0; i < 20 && !quit; i++) {
                        Delay(50);
                        poll_ui();
                    }
                    if (quit)
                        break;
                    if (check()) {
                        show = newer();
                        break;
                    }
                    net_close();
                }
            SelectOutput(old);
            if (nil) Close(nil);
        }
        if (show && open_window()) {
            show_versions();
            buttons();
            if (rel.version[0])
                show_notes();
            if (r < 0)
                end(FALSE, "");
            else
                status(r > 0 ? "The last update had been cut short; it is finished now." :
                       rel.version[0] ? "There is a new version. Update installs it." :
                       "Check Now asks GitHub for the latest version.");
            run_window();
        } else if (show)
            rc = RETURN_FAIL;
    }
    net_close();
    free(rel.notes);
    RemPort(myport);
    DeleteMsgPort(myport);
    zc_close();
    if (rd) FreeArgs(rd);
    return rc;
}
