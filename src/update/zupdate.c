/*
 * ZorroUpdate - new versions of Zorro from its releases on GitHub
 *
 * Reads the catalogue (catalogue.h) from Zorro's repository on GitHub over
 * HTTPS (AmiSSL): the versions of Zorro and of its parts - Tachyon, the fonts -
 * with the size and SHA-256 of each package. It is signed with a key that is
 * not on GitHub (keys.h has its public half), so that nobody who gets into
 * the account there can hand out something else. Fetches what is ticked and
 * puts it in the place of the old.
 *
 * Programs of others that Zorro did not change (AmiPart, iGame) come from
 * their own repositories: the catalogue says which, and what their newest
 * release has is taken when it is newer than the catalogue (ask_makers).
 *
 * Runs from the Zorro menus, its icon, or a
 * Shell:
 *
 *   CHECK      only say whether there is a new version (RC 5: there is)
 *   UPDATE     install it
 *   FILE name  install a package that is here already
 *   PART id    install a part, or bring it up to date (CHECK shows them)
 *   TO drawer  with PART tachyon, amipart, igame: where its drawer goes when it is new
 *   RESTORE    the programs of before the last update
 *   AUTO       check if a week has passed; a window only if there is news
 *
 * Installing (install_files): nothing in use is touched until every new
 * file lies next to its old one as <name>.new, read back and compared, and
 * the old ones are copied to Zorro-old. Then the list of the names goes to
 * Zorro-old/swap, and each .new takes its place. Should the Amiga stop in
 * the middle, the next start of ZorroUpdate finds the list and goes on.
 * The parts go the same way (install_part), but of them only the old Tachyon
 * is kept, as Tachyon.old in its drawer.
 */
#include <exec/memory.h>
#include <exec/execbase.h>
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
#include "catalogue.h"
#include "ghlatest.h"
#include "keys.h"
#include "../webpaths.h"
#include "../progpaths.h"

#define VERSION "1.2"
static const char ver[] __attribute__((used)) = "$VER: ZorroUpdate " VERSION " (1.1.2027)";

extern void __stkinit(void);        /* a stack of our own, as in ZorroNet */
void *__stkinit_ref = __stkinit;
unsigned long __stack = 65536;      /* OpenSSL's certificates need it */

struct Library *SocketBase, *AmiSSLMasterBase, *AmiSSLBase, *AmiSSLExtBase;

#define RAW_HOST "raw.githubusercontent.com"
#ifndef CATALOGUE_URL
#define CATALOGUE_URL "https://" RAW_HOST "/DeltaSoft-Amiga/Zorro/master/update/catalogue"
#endif
#define OLDDIR   "PROGDIR:Zorro-old"
#define JOURNAL  OLDDIR "/swap"
#define PACKAGE  "PROGDIR:ZorroUpdate.lha"
#define PREFS    "ENVARC:Zorro/Update.prefs"
#define FONTDIR  "FONTS:Unicode"
#define MAXFILES 120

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
static Catalogue cat;
static char *cat_text;              /* cat points into it */
static ULONG serial;                /* of the newest catalogue seen: an older one is not taken */

/* what can be had, as the window shows it: Zorro first (part NULL), then the parts */
enum { NOT_HERE, OLDER, UP_TO_DATE, OTHERS };       /* OTHERS: a Tachyon that is not ours; it is left alone */
static struct Item {
    const CatPart *part;
    int state;
    BOOL can, tick;
    char here[24], size[12];
} item[CAT_PARTS + 1];
static int nitems;
static char seen[200];              /* the ids of the parts that were shown once: ",tachyon,fonts," */

/* ------------------------------------------------------------------ */
/* the window                                                          */

enum { G_HAVE = 1, G_LATEST, G_PARTS, G_NOTES, G_GAUGE, G_STATUS, G_AUTO, G_CHECK, G_UPDATE, G_FILE, G_RESTORE, G_CLOSE, G_MAX };
static Object *win, *gad[G_MAX];
static struct Window *w;
static struct List notes, parts;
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
static char ver_rest[24];           /* and what follows its number: "-beta-zorro" */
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
    if ((buf = AllocVec(16384 + 160, MEMF_ANY))) {
        while (!ok && (n = Read(fh, buf + keep, 16384)) > 0) {
            n += keep;
            for (i = 0; i < n - wl - 40; i++)
                if (buf[i] == '$' && !memcmp(buf + i, want, wl)) {
                    int o = 0;
                    char *p = buf + i + wl;
                    while (o < len - 1 && ((*p >= '0' && *p <= '9') || *p == '.'))
                        out[o++] = *p++;
                    out[o] = 0;
                    snprintf(ver_rest, sizeof(ver_rest), "%.20s", p);
                    ok = o > 0;
                    break;
                }
            keep = n < wl + 40 ? n : wl + 40;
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

/* old: its name in Zorro-old. A file of a part has "@" there, or "@!" when the
 * one it replaces stays next to it as <name>.old */
static struct { char target[160]; char old[40]; } files[MAXFILES];
static int nfiles;

/* where the new file waits. Those of the parts have short names: an ordinary
 * Amiga disk keeps only 30 characters */
static void new_name(int i, char *b, int len)
{
    if (files[i].old[0] == '@') {
        int n = (char *)FilePart((STRPTR)files[i].target) - files[i].target;
        snprintf(b, len, "%.*sz%03d.new", n, files[i].target, i);
    } else
        snprintf(b, len, "%s.new", files[i].target);
}

static void drop_new(void)
{
    char b[180];
    int i;
    for (i = 0; i < nfiles; i++) {
        new_name(i, b, sizeof(b));
        DeleteFile((STRPTR)b);
    }
}

/* the .new files of the list take their places; can be done again */
static BOOL do_swap(void)
{
    char n[180];
    int i;
    BOOL ok = TRUE;
    for (i = 0; i < nfiles; i++) {
        new_name(i, n, sizeof(n));
        if (!there(n))
            continue;                   /* done before */
        if (!strcmp(files[i].old, "@!") && there(files[i].target)) {
            char k[180];
            snprintf(k, sizeof(k), "%s.old", files[i].target);
            SetProtection((STRPTR)k, 0);
            DeleteFile((STRPTR)k);
            Rename((STRPTR)files[i].target, (STRPTR)k);
        }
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
        if (nfiles)
            flush_disk(files[nfiles - 1].target);
        DeleteFile((STRPTR)JOURNAL);
        flush_disk("PROGDIR:");
    }
    return ok;
}

/* an update that was cut short is finished: 1 = there was one, 0 = none */
static int resume(void)
{
    char line[180];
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
        if (nfiles < MAXFILES && line[0] == '@') {
            BOOL keep = line[1] == '!';
            strcpy(files[nfiles].old, keep ? "@!" : "@");
            snprintf(files[nfiles++].target, sizeof(files[0].target), "%s", line + 1 + keep);
        } else if (nfiles < MAXFILES && (!strncmp(line, "PROGDIR:", 8) || !strncmp(line, "C:", 2))) {
            files[nfiles].old[0] = 0;
            snprintf(files[nfiles++].target, sizeof(files[0].target), "%s", line);
        }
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

/* the list of what goes where: from here on the change can be finished */
static BOOL write_journal(void)
{
    char b[180];
    BPTR fh;
    int i;
    BOOL ok = FALSE;
    if ((fh = CreateDir((STRPTR)OLDDIR)))
        UnLock(fh);
    if ((fh = Open((STRPTR)JOURNAL, MODE_NEWFILE))) {
        ok = TRUE;
        for (i = 0; i < nfiles; i++) {
            snprintf(b, sizeof(b), "%s%s\n", files[i].old[0] == '@' ? files[i].old : "", files[i].target);
            ok = ok && FPuts(fh, (STRPTR)b) == 0;
        }
        ok = ok && FPuts(fh, (STRPTR)"end\n") == 0;
        ok = Close(fh) && ok;
    }
    if (!ok) {
        DeleteFile((STRPTR)JOURNAL);
        snprintf(err, sizeof(err), "The disk of Zorro cannot be written.");
    }
    return ok;
}

/* every target has its .new: keep the old ones, then swap.
 * keep: FALSE when it is the old ones that come back */
static BOOL finish_install(BOOL keep)
{
    char p[80];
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
    if (ok)
        ok = write_journal();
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

/* the entries at at[] become the new files, each read back */
static BOOL unpack_files(Arc *a, const long *at)
{
    LhaEntry e;
    char b[180];
    int i;
    BOOL ok = TRUE;
    for (i = 0; ok && i < nfiles; i++) {
        OutF o;
        const char *x;
        new_name(i, b, sizeof(b));
        o.bad = FALSE;
        if (lha_entry(arc_read, a, at[i], &e) != 1 || !(o.fh = Open((STRPTR)b, MODE_NEWFILE))) {
            snprintf(err, sizeof(err), "%s cannot be written.", b);
            ok = FALSE;
            break;
        }
        x = lha_unpack(arc_read, a, &e, out_write, &o);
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
    return ok;
}

static BOOL install_package(const char *path, char *newver)
{
    Arc a;
    LhaEntry e;
    long pos = 0;
    int r;
    ULONG need = 0;
    BOOL cmds = there("C:zopen") || there("C:zdel") || there("C:zsel"), prog = FALSE, ok = TRUE;
    static long at[MAXFILES];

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
    ok = ok && unpack_files(&a, at);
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
    return !strcmp(h, "github.com") || !strcmp(h, "api.github.com") || (n > t && !strcmp(h + n - t, tail));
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
                     "*/*", range);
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
#ifdef TEST_FILES       /* for tools/farm/parts.py: Work:net/<name> is what the net would give */
    {
        char t[160];
        BPTR in;
        snprintf(t, sizeof(t), "Work:net/%s", (char *)FilePart((STRPTR)url));
        if (strstr(url, "/repos/")) {   /* .../repos/<owner>/<name>/releases/latest: <name>.json */
            const char *q = strchr(strstr(url, "/repos/") + 7, '/') + 1;
            snprintf(t, sizeof(t), "Work:net/%.*s.json", (int)strcspn(q, "/"), q);
        }
        if ((in = Open((STRPTR)t, MODE_OLDFILE))) {
            unsigned char d[EVP_MAX_MD_SIZE];
            char *b = mem ? mem : AllocVec(32768, MEMF_ANY);
            unsigned int i;
            if (!net_open()) return -1;
            md = EVP_MD_CTX_new();
            EVP_DigestInit_ex(md, EVP_sha256(), NULL);
            while ((n = Read(in, b, mem ? size - 1 : 32768)) > 0) {
                have_now += n;
                if (mem) { b[n] = 0; break; }
                Write(fh, b, n);
                EVP_DigestUpdate(md, b, n);
                progress(have_now, size);
                if (cancel) break;
            }
            Close(in);
            EVP_DigestFinal_ex(md, d, &i);
            for (i = 0; sha && i < 32; i++) snprintf(sha + i * 2, 3, "%02x", d[i]);
            EVP_MD_CTX_free(md);
            if (!mem) FreeVec(b);
            if (cancel) { snprintf(err, sizeof(err), "Stopped."); return -1; }
            return have_now;
        }
    }
#endif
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
    return cat.program.version && version_num(cat.program.version) > version_num(have);
}

/* the bytes of the file, 0 if it is not there; its whole name must be there too: an ordinary Amiga disk cuts it at
 * 30 characters, and a font without its ".ttf" is found by nobody */
static ULONG file_size(const char *path)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    ULONG n = 0;
    if (l && fib && Examine(l, fib) && fib->fib_DirEntryType < 0 &&
        strlen((char *)fib->fib_FileName) == strlen((char *)FilePart((STRPTR)path)))
        n = fib->fib_Size;
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    return n;
}

/* the Tachyon that is here: its path, or FALSE. ver: its version; ours: it is one of Zorro's makers */
static BOOL find_tachyon(char *path, int len, char *ver, int vlen, BOOL *ours)
{
    static const char *usual[] = { WEB_USUAL, NULL };
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR wp = me->pr_WindowPtr;
    BOOL ok = FALSE;
    int i;
    LONG n;
    me->pr_WindowPtr = (APTR)-1;        /* no "please insert volume" */
    n = GetVar((STRPTR)"Zorro/Browser", (STRPTR)path, len, 0);
    while (n > 0 && (path[n - 1] == '\n' || path[n - 1] == ' '))
        path[--n] = 0;
    if (n > 0 && !Stricmp(FilePart((STRPTR)path), (STRPTR)"Tachyon"))
        ok = file_version(path, "Tachyon", ver, vlen);
    for (i = 0; !ok && usual[i]; i++) {
        snprintf(path, len, "%s", usual[i]);
        ok = file_version(path, "Tachyon", ver, vlen);
    }
    me->pr_WindowPtr = wp;
    *ours = ok && strstr(ver_rest, "-zorro") != NULL;
    return ok;
}

/* a program of others that is here: its path, or FALSE. ver: its version */
static BOOL find_program(const char *name, char *path, int len, char *ver, int vlen)
{
    static const char *usual[] = { PROG_DRAWERS, NULL };
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR wp = me->pr_WindowPtr;
    char var[40];
    BOOL ok = FALSE;
    int i;
    LONG n;
    me->pr_WindowPtr = (APTR)-1;        /* no "please insert volume" */
    snprintf(var, sizeof(var), PROG_VAR, name);
    n = GetVar((STRPTR)var, (STRPTR)path, len, 0);
    while (n > 0 && (path[n - 1] == '\n' || path[n - 1] == ' '))
        path[--n] = 0;
    if (n > 0)
        ok = file_version(path, name, ver, vlen);
    for (i = 0; !ok && usual[i]; i++) {
        snprintf(path, len, "%s%s/%s", usual[i], name, name);
        ok = file_version(path, name, ver, vlen);
    }
    me->pr_WindowPtr = wp;
    return ok;
}

/* just installed, LIBS: has it after the next restart only */
static BOOL have_mui(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR wp = me->pr_WindowPtr;
    BOOL y;
    me->pr_WindowPtr = (APTR)-1;
    y = there("LIBS:muimaster.library") || there("MUI:Libs/muimaster.library");
    me->pr_WindowPtr = wp;
    return y;
}

/* a class of MUI that is here: its path and version, or FALSE */
static BOOL find_class(const char *name, char *path, int len, char *ver, int vlen)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR wp = me->pr_WindowPtr;
    BOOL ok;
    me->pr_WindowPtr = (APTR)-1;
    snprintf(path, len, "MUI:Libs/mui/%s", name);
    if (!(ok = file_version(path, name, ver, vlen))) {
        snprintf(path, len, "LIBS:mui/%s", name);
        ok = file_version(path, name, ver, vlen);
    }
    me->pr_WindowPtr = wp;
    return ok;
}

/* what of the catalogue is here, and in which version */
static void look_around(void)
{
    int i, k;
    if (!cat.program.version) {
        nitems = 0;
        return;
    }
    for (i = 0; i <= cat.nparts; i++) {
        struct Item *t = &item[i];
        const CatPart *p = i ? &cat.part[i - 1] : NULL;
        t->part = p;
        t->can = TRUE;
        t->here[0] = 0;
        if (!p) {
            snprintf(t->here, sizeof(t->here), "%s", have);
            t->state = !have[0] ? NOT_HERE : newer() ? OLDER : UP_TO_DATE;
        } else if (p->into == INTO_TACHYON) {
            char path[256];
            BOOL ours;
            t->state = NOT_HERE;
            if (find_tachyon(path, sizeof(path), t->here, sizeof(t->here), &ours))
                t->state = !ours ? OTHERS : version_cmp(t->here, p->get.version) < 0 ? OLDER : UP_TO_DATE;
        } else if (p->into == INTO_PROGRAM) {
            char path[256];
            t->state = !find_program(p->prog, path, sizeof(path), t->here, sizeof(t->here)) ? NOT_HERE :
                       version_cmp(t->here, p->get.version) < 0 ? OLDER : UP_TO_DATE;
        } else if (p->into == INTO_MUI) {
            char path[180];
            t->state = !find_class(p->prog, path, sizeof(path), t->here, sizeof(t->here)) ? NOT_HERE :
                       version_cmp(t->here, p->get.version) < 0 ? OLDER : UP_TO_DATE;
        } else {
            int n = 0;
            for (k = p->file; k < p->file + p->nfiles; k++) {
                char b[180];
                snprintf(b, sizeof(b), FONTDIR "/%s", cat.files[k].name);
                if (file_size(b) == cat.files[k].size) {
                    n++;
                    continue;
                }
                if (!cat.files[k].old)
                    continue;
                snprintf(b, sizeof(b), FONTDIR "/%s", cat.files[k].old);
                if (file_size(b) == cat.files[k].size)
                    n++;
            }
            t->state = !n ? NOT_HERE : n < p->nfiles ? OLDER : UP_TO_DATE;
            strcpy(t->here, !n ? "" : n < p->nfiles ? "not all" : "installed");
        }
        if (p && (p->needs & NEEDS_LATER)) {
            t->can = FALSE;
            strcpy(t->size, "newer Zorro");
        } else if (p && (p->needs & NEEDS_FPU) && !(SysBase->AttnFlags & (AFF_68881 | AFF_68882 | AFF_FPU40))) {
            t->can = FALSE;
            strcpy(t->size, "needs FPU");
        } else if (p && (p->needs & NEEDS_MUI) && !have_mui()) {
            t->can = FALSE;
            strcpy(t->size, "needs MUI");
        } else
            snprintf(t->size, sizeof(t->size), "%lu KB", ((p ? p->get.size : cat.program.size) + 1023) / 1024);
        t->tick = t->can && t->state == OLDER;
    }
    nitems = cat.nparts + 1;
}

static BOOL was_seen(const char *id)
{
    char b[32];
    snprintf(b, sizeof(b), ",%s,", id);
    return strstr(seen, b) != NULL;
}

/* is there something to tell? After look_around() */
static BOOL news(void)
{
    int i;
    for (i = 0; i < nitems; i++)
        if (item[i].can && (item[i].state == OLDER || (item[i].part && item[i].part->into != INTO_MUI && item[i].state == NOT_HERE && !was_seen(item[i].part->id))))
            return TRUE;
    return FALSE;
}

/* is it signed with one of our keys? */
static BOOL signed_by_us(const char *text, LONG len, const unsigned char *sig)
{
    int i;
    BOOL ok = FALSE;
    for (i = 0; i < 2 && !ok; i++) {
        EVP_PKEY *k = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, cat_keys[i], 32);
        EVP_MD_CTX *m = EVP_MD_CTX_new();
        ok = k && m && EVP_DigestVerifyInit(m, NULL, NULL, NULL, k) == 1 &&
             EVP_DigestVerify(m, sig, 64, (const unsigned char *)text, len) == 1;
        if (m) EVP_MD_CTX_free(m);
        if (k) EVP_PKEY_free(k);
    }
    ERR_clear_error();
    return ok;
}

#define ANSWER 65536
static char status_line[80];
static BOOL ask_github(void)
{
    char *j = AllocVec(ANSWER, MEMF_ANY);
    unsigned char sig[64];
    Catalogue c;
    LONG n, at;
    if (!j) {
        snprintf(err, sizeof(err), "Not enough memory.");
        return FALSE;
    }
    status("Asking GitHub... (a 68020 needs a while for the secure connection)");
    if ((n = https_get(CATALOGUE_URL, j, 0, ANSWER, NULL)) >= 0) {
        if ((at = cat_signature(j, n, sig)) < 0 || !signed_by_us(j, at, sig))
            snprintf(err, sizeof(err), "The list of versions is not signed by Zorro's makers, so it is not used. "
                     "If this stays so, look at Zorro's page on GitHub.");
        else if (!cat_parse(j, at, &c))
            snprintf(err, sizeof(err), "The list of versions is not understood. Fetch the newest Zorro from its page on GitHub.");
        else if (c.serial < serial)
            snprintf(err, sizeof(err), "GitHub gave an older list of versions than the last time, so it is not used. Try again later.");
        else {
            if (cat_text) FreeVec(cat_text);
            cat_text = j;
            cat = c;
            serial = c.serial;
            return TRUE;
        }
    }
    FreeVec(j);
    return FALSE;
}

/* is there a newer release of a program of others, in its own repository? Then
 * p is that one. Nothing is said when it cannot be told: what the catalogue
 * has is good, too. FALSE: stopped */
static BOOL asked[CAT_PARTS];       /* in this check() */

static BOOL ask_makers(const CatPart *part)
{
    static GhLatest newest[CAT_PARTS];
    CatPart *p = &cat.part[part - cat.part];
    GhLatest g;
    char url[160], *j;
    LONG n;
    int k = part - cat.part;
    if (!p->repo)
        return TRUE;
    if (!asked[k] && (j = AllocVec(ANSWER, MEMF_ANY))) {
        snprintf(url, sizeof(url), "https://api.github.com/repos/%s/releases/latest", p->repo);
        snprintf(status_line, sizeof(status_line), "Asking the makers of %s...", p->prog);
        status(status_line);
        n = https_get(url, j, 0, ANSWER, NULL);
        if (n > 0 && gh_latest(j, p->repo, p->pattern, &g)) {
            newest[k] = g;
            asked[k] = TRUE;
        }
        FreeVec(j);
        if (cancel)
            return FALSE;
        err[0] = 0;
    }
    if (asked[k] && version_cmp(newest[k].version, p->get.version) > 0) {
        p->get.version = newest[k].version;
        p->get.sha256 = newest[k].sha256;
        p->get.url = newest[k].url;
        p->get.size = newest[k].size;
    }
    return TRUE;
}

/* the package of f, as PACKAGE in Zorro's drawer; checked */
static BOOL fetch(const CatFetch *f, const char *what)
{
    char sha[65] = "", t[120];
    BPTR fh;
    LONG n;
    BOOL ok;
    if (f->size > 32UL << 20 || free_bytes("PROGDIR:") < f->size + 65536) {
        snprintf(err, sizeof(err), "The disk of Zorro is too full for the package.");
        return FALSE;
    }
    if (!(fh = Open((STRPTR)PACKAGE, MODE_NEWFILE))) {
        snprintf(err, sizeof(err), "The drawer of Zorro cannot be written.");
        return FALSE;
    }
    snprintf(t, sizeof(t), "Fetching %.80s...", what);
    status(t);
    n = https_get(f->url, NULL, fh, f->size, sha);
    ok = Close(fh) && n >= 0;
    if (ok && ((ULONG)n != f->size || strcmp(sha, f->sha256))) {
        snprintf(err, sizeof(err), "The package is not the one that its makers put there (SHA-256). It was thrown away.");
        ok = FALSE;
    }
    if (!ok)
        DeleteFile((STRPTR)PACKAGE);
    return ok;
}

static BOOL fetch_and_install(char *newver)
{
    BOOL ok = fetch(&cat.program, "Zorro");
    if (ok)
        ok = install_package(PACKAGE, newver);
    DeleteFile((STRPTR)PACKAGE);
    return ok;
}

/* ------------------------------------------------------------------ */
/* the parts                                                           */

/* the drawers that lead to a file */
static void make_drawers(const char *path)
{
    char b[180];
    int i;
    snprintf(b, sizeof(b), "%s", path);
    for (i = 0; b[i]; i++)
        if (b[i] == '/') {
            BPTR l;
            b[i] = 0;
            if (!there(b) && (l = CreateDir((STRPTR)b)))
                UnLock(l);
            b[i] = '/';
        }
}

/* is name one of the words of list? */
static BOOL word_of(const char *list, const char *name)
{
    size_t n = strlen(name);
    const char *q;
    for (q = list; q && (q = strstr(q, name)); q += n)
        if ((q == list || q[-1] == ' ') && (!q[n] || q[n] == ' '))
            return TRUE;
    return FALSE;
}

/* a program in several files, one for each processor ("iGame", "iGame.030"...):
 * which one is for name, 0 = all of them, -1 = not for this system */
static int for_cpu(const char *prog, const char *name)
{
    size_t n = strlen(prog);
    if (strncmp(name, prog, n) || name[n] != '.')
        return -1;
    name += n + 1;
    return !strcmp(name, "020") ? 20 : !strcmp(name, "030") ? 30 : !strcmp(name, "040") ? 40 : !strcmp(name, "060") ? 60 : -1;
}

static int my_cpu(void)
{
    UWORD f = SysBase->AttnFlags;
#ifdef TEST_FILES
    char t[8];
    if (GetVar((STRPTR)"TestCPU", (STRPTR)t, sizeof(t), 0) > 0)
        return atoi(t);
#endif
    return f & (1 << 7) ? 60 : f & AFF_68040 ? 40 : f & AFF_68030 ? 30 : f & AFF_68020 ? 20 : 0;
}

static int best_cpu;                /* the one that is taken, of those in the package */

/* without the drawer that everything in the package may be in: "iGame-v3.0.0/" */
static const char *inside(const char *prog, const char *n)
{
    size_t k = strlen(prog);
    const char *q = strchr(n, '/');
    return q && !strncmp(n, prog, k) && (n[k] == '/' || n[k] == '-') ? q + 1 : n;
}

static BOOL pick_program(const CatPart *p, const char *full, const char *dir, char *target, int len, char *old)
{
    const char *n = inside(p->prog, full), *q;
    size_t k = strlen(p->prog), l = strlen(n);
    BOOL info = l > 5 && !Stricmp((STRPTR)n + l - 5, (STRPTR)".info");
    int cpu = 0;
    if (!l || *n == '/' || strstr(n, "//") || strstr(n, "..") || strlen(dir) + l + 8 > (ULONG)len)
        return FALSE;
    for (q = n; *q; q++)
        if (*q == ':' || (UBYTE)*q < 32)
            return FALSE;
    /* the icon of the drawer itself, next to it: "iGame-v3.0.0.info" */
    if (n == full && info && !strncmp(n, p->prog, k) && n[k] == '-' && !strchr(n, '/')) {
        snprintf(target, len, "%s.info", dir);
        return !there(target);
    }
    if (!strncmp(n, "Install-", 8) && !strchr(n, '/'))
        return FALSE;                   /* its own installer: this is one */
    if (!strcmp(n, p->prog) || (!info && !strchr(n, '/') && (cpu = for_cpu(p->prog, n)) > 0)) {
        if ((n[k] ? cpu : 0) != best_cpu)
            return FALSE;
        snprintf(target, len, "%s/%s", dir, p->prog);
        strcpy(old, "@!");
        return TRUE;
    }
    if (!strncmp(n, p->prog, k) && n[k] == '.' && (!strcmp(n + k, ".MOS") || !strcmp(n + k, ".OS4")))
        return FALSE;
    snprintf(target, len, "%s/%s", dir, n);
    if (!strncmp(n, "catalogs/", 9)) {
        /* locale.library has these three under their own names */
        static const char *const lang[] = { "french/", "fran\347ais/", "german/", "deutsch/", "turkish/", "t\374rk\347e/" };
        for (cpu = 0; cpu < 6; cpu += 2)
            if (!strncmp(n + 9, lang[cpu], strlen(lang[cpu])))
                snprintf(target, len, "%s/catalogs/%s%s", dir, lang[cpu + 1], n + 9 + strlen(lang[cpu]));
    }
    /* an icon may have tooltypes of the user, or another place */
    return !((info || word_of(p->keep, n)) && there(target));
}

/* where an entry of a part's package goes; FALSE: it stays out. dir: Tachyon's drawer */
static BOOL pick_part(const CatPart *p, const LhaEntry *e, const char *dir, char *target, int len, char *old)
{
    const char *n = e->name, *q;
    int k;
    strcpy(old, "@");
    if (p->into == INTO_FONTS) {
        if ((q = strrchr(n, '/')))
            n = q + 1;
        snprintf(target, len, FONTDIR "/%s", n);
        if (!strcmp(n, "LICENCES.txt"))
            return TRUE;
        for (k = p->file; k < p->file + p->nfiles; k++)
            if (!strcmp(n, cat.files[k].name))
                return cat.files[k].size == e->osize;
        return FALSE;
    }
    if (p->into == INTO_PROGRAM)
        return pick_program(p, n, dir, target, len, old);
    if (p->into == INTO_MUI) {          /* ".../Libs/MUI/AmigaOS3/TextEditor.mcc" and what else is there */
        static const char from[] = "/Libs/MUI/AmigaOS3/";
        if (!(q = strstr(n, from)) || !*(q += sizeof(from) - 1) || strpbrk(q, "/:") || strlen(q) > 30)
            return FALSE;
        for (k = 0; q[k]; k++)
            if ((UBYTE)q[k] <= 32)
                return FALSE;
        snprintf(target, len, "%s/%s", dir, q);
        return TRUE;
    }
    if (!strcmp(n, "C/zweb")) {         /* the command that opens it */
        strcpy(target, "C:zweb");
        return TRUE;
    }
    if (!strcmp(n, "Tachyon.info")) {
        snprintf(target, len, "%s.info", dir);
        return !there(target);
    }
    if (strncmp(n, "Tachyon/", 8) || strstr(n, "//") || strstr(n, "..") || strlen(dir) + strlen(n) > (ULONG)len)
        return FALSE;
    for (q = n; *q; q++)
        if (*q == ':' || (UBYTE)*q < 32)
            return FALSE;
    snprintf(target, len, "%s/%s", dir, n + 8);
    if (!strcmp(n, "Tachyon/Tachyon"))
        strcpy(old, "@!");
    return TRUE;
}

/* dir: the drawer of Tachyon, the program ("...Tachyon") or the classes; not for the fonts */
static BOOL install_part(const CatPart *p, const char *dir)
{
    static long at[MAXFILES];
    char t[180];
    const char *into = p->into == INTO_FONTS ? "FONTS:" : t;
    Arc a;
    LhaEntry e;
    long pos = 0;
    int r, i, wanted = 0;
    BOOL ok;

    if (!(a.fh = Open((STRPTR)PACKAGE, MODE_OLDFILE))) {
        snprintf(err, sizeof(err), "The package cannot be opened.");
        return FALSE;
    }
    status("Unpacking...");
    nfiles = 0;
    un_done = un_total = 0;
    best_cpu = 0;
    if (p->into == INTO_PROGRAM) {
        while ((r = lha_entry(arc_read, &a, pos, &e)) > 0) {
            int c = for_cpu(p->prog, inside(p->prog, e.name));
            if (c > best_cpu && c <= my_cpu())
                best_cpu = c;
            pos = e.next;
        }
        pos = 0;
    }
    while ((r = lha_entry(arc_read, &a, pos, &e)) > 0) {
        if (nfiles < MAXFILES && e.osize && pick_part(p, &e, dir, files[nfiles].target, sizeof(files[0].target), files[nfiles].old)) {
            if (p->into == INTO_MUI ? !strcmp((char *)FilePart((STRPTR)files[nfiles].target), p->prog) :
                p->into == INTO_FONTS ? strcmp((char *)FilePart((STRPTR)files[nfiles].target), "LICENCES.txt") != 0 :
                                        !strcmp(files[nfiles].old, "@!"))
                wanted++;
            at[nfiles++] = pos;
            un_total += e.osize;
        }
        pos = e.next;
    }
    ok = r == 0 && wanted == (p->into == INTO_FONTS ? p->nfiles : 1);
    if (!ok)
        snprintf(err, sizeof(err), "The package is damaged.");
    if (ok) {
        for (i = 0; i < nfiles; i++)
            make_drawers(files[i].target);
        snprintf(t, sizeof(t), "%s", dir ? dir : "");
        if (free_bytes(into) < un_total + 65536) {
            snprintf(err, sizeof(err), "%.60s: the disk needs %lu KB free for this.", into, (unsigned long)(un_total + 65536) / 1024);
            ok = FALSE;
        }
    }
    ok = ok && !in_use() && unpack_files(&a, at);
    Close(a.fh);
    if (!ok) {
        drop_new();
        return FALSE;
    }
    status("Putting the files in place...");
    flush_disk(files[0].target);
    flush_disk("C:");
    if (!write_journal()) {
        drop_new();
        return FALSE;
    }
    flush_disk("PROGDIR:");
    if (!do_swap())
        return FALSE;
    for (i = p->file; i < p->file + p->nfiles; i++)     /* the same letters twice are of no use */
        if (cat.files[i].old) {
            snprintf(t, sizeof(t), FONTDIR "/%s", cat.files[i].old);
            DeleteFile((STRPTR)t);
        }
    return TRUE;
}

static const char *drawer_name(const CatPart *p)
{
    return p->into == INTO_TACHYON ? "Tachyon" : p->into == INTO_PROGRAM ? p->prog : NULL;
}

/* fetches p and installs it. dir: its drawer if it is new (not for the fonts) */
static BOOL bring_part(const CatPart *p, const char *dir)
{
    char path[256] = "", v[24];
    BOOL ours, ok;
    int i;
    for (i = 0; p->with && i < cat.nparts; i++)         /* what it does not work without */
        if (word_of(p->with, cat.part[i].id) && cat.part[i].into == INTO_MUI && !bring_part(&cat.part[i], NULL))
            return FALSE;
    if (!ask_makers(p))
        return FALSE;
    if (p->into == INTO_MUI) {
        if (find_class(p->prog, path, sizeof(path), v, sizeof(v))) {
            if (version_cmp(v, p->get.version) >= 0)
                return TRUE;                            /* it came with another part */
            *PathPart((STRPTR)path) = 0;
            dir = path;
        } else
            dir = there("MUI:Libs") ? "MUI:Libs/mui" : "LIBS:mui";
    } else
    if (drawer_name(p)) {
        if (!dir && (p->into == INTO_PROGRAM ? find_program(p->prog, path, sizeof(path), v, sizeof(v)) :
                                               find_tachyon(path, sizeof(path), v, sizeof(v), &ours))) {
            /* where it is now */
            *PathPart((STRPTR)path) = 0;
            dir = path;
        }
        if (!dir || strlen(dir) > 100) {
            snprintf(err, sizeof(err), dir ? "The path of %s's drawer is too long." : "%s needs a drawer to go to.", drawer_name(p));
            return FALSE;
        }
    } else
        dir = NULL;
    ok = fetch(&p->get, p->name) && install_part(p, dir);
    DeleteFile((STRPTR)PACKAGE);
    if (ok && p->into == INTO_TACHYON && !there("ENVARC:Zorro/Browser")) {
        /* Zorro's Web Browser menu finds it with this; a browser chosen before stays */
        BPTR l = CreateDir((STRPTR)"ENVARC:Zorro");
        char b[256];
        if (l) UnLock(l);
        snprintf(b, sizeof(b), "%s/Tachyon", dir);
        SetVar((STRPTR)"Zorro/Browser", (STRPTR)b, -1, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
    }
    if (ok && p->into == INTO_PROGRAM) {
        /* Zorro's Tools menu and the next update find it with this */
        BPTR l = CreateDir((STRPTR)"ENVARC:Zorro");
        char b[256], var[40];
        if (l) UnLock(l);
        snprintf(var, sizeof(var), PROG_VAR, p->prog);
        snprintf(b, sizeof(b), "%s%s%s", dir, dir[strlen(dir) - 1] == ':' ? "" : "/", p->prog);
        SetVar((STRPTR)var, (STRPTR)b, -1, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
    }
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
    char line[240];
    BPTR fh = Open((STRPTR)PREFS, MODE_OLDFILE);
    if (!fh)
        return;
    while (FGets(fh, (STRPTR)line, sizeof(line) - 1)) {
        if (!strncmp(line, "auto=", 5))
            autocheck = line[5] == '1';
        else if (!strncmp(line, "last=", 5))
            lastday = atol(line + 5);
        else if (!strncmp(line, "serial=", 7))
            serial = strtoul(line + 7, NULL, 10);
        else if (!strncmp(line, "seen=", 5))
            snprintf(seen, sizeof(seen), "%.*s", (int)strcspn(line + 5, "\n"), line + 5);
    }
    Close(fh);
}

static void prefs_save(void)
{
    BPTR fh = CreateDir((STRPTR)"ENVARC:Zorro");
    if (fh)
        UnLock(fh);
    if ((fh = Open((STRPTR)PREFS, MODE_NEWFILE))) {
        FPrintf(fh, (STRPTR)"auto=%ld\nlast=%ld\nserial=%lu\nseen=%s\n", (LONG)autocheck, lastday, serial, (ULONG)seen);
        Close(fh);
    }
}

static BOOL check(void)
{
    int i;
    memset(asked, 0, sizeof(asked));    /* another list may have them in another order */
    if (!ask_github())
        return FALSE;
    /* those that are here; the others are asked about when they are wanted */
    look_around();
    for (i = 1; i < nitems; i++)
        if (item[i].state != NOT_HERE && !ask_makers(item[i].part))
            return FALSE;
    lastday = today();
    prefs_save();
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* the window's work                                                   */

static struct ColumnInfo part_cols[] = {
    { 50, (STRPTR)"Program or part", CIF_WEIGHTED }, { 17, (STRPTR)"Installed", CIF_WEIGHTED },
    { 15, (STRPTR)"Newest", CIF_WEIGHTED }, { 18, (STRPTR)"To fetch", CIF_WEIGHTED },
    { -1, (STRPTR)~0UL, -1UL } };

/* what the window has shown is no news the next time */
static void mark_seen(void)
{
    int i;
    BOOL more = FALSE;
    for (i = 1; i < nitems; i++)
        if (!was_seen(item[i].part->id) && strlen(seen) + strlen(item[i].part->id) + 3 < sizeof(seen)) {
            if (!seen[0])
                strcpy(seen, ",");
            strcat(seen, item[i].part->id);
            strcat(seen, ",");
            more = TRUE;
        }
    if (more)
        prefs_save();
}

static void show_parts(void)
{
    int i;
    set(G_PARTS, LISTBROWSER_Labels, ~0UL);
    FreeListBrowserList(&parts);
    for (i = 0; win && i < nitems; i++) {
        struct Item *t = &item[i];
        struct Node *nd = AllocListBrowserNode(4, LBNA_UserData, (ULONG)t,
            LBNA_CheckBox, t->can && t->state != UP_TO_DATE, LBNA_Checked, t->tick,
            LBNA_Column, 0, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)(t->part ? t->part->name : "Zorro"),
            LBNA_Column, 1, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)(t->here[0] ? t->here : "-"),
            LBNA_Column, 2, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)(t->part ? t->part->get.version : cat.program.version),
            LBNA_Column, 3, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)(t->state == UP_TO_DATE ? "-" : t->size), TAG_DONE);
        if (nd)
            AddTail(&parts, nd);
    }
    set(G_PARTS, LISTBROWSER_Labels, (ULONG)&parts);
    if (win)
        mark_seen();
}

/* how many are ticked */
static int ticked(void)
{
    int i, n = 0;
    for (i = 0; i < nitems; i++)
        n += item[i].tick;
    return n;
}

static void buttons(void);

/* a tick, or a line that was clicked: what it is */
static void part_clicked(void)
{
    struct Node *nd;
    ULONG cur = 0;
    GetAttr(LISTBROWSER_SelectedNode, gad[G_PARTS], &cur);
    for (nd = parts.lh_Head; nd->ln_Succ; nd = nd->ln_Succ) {
        struct Item *t = NULL;
        ULONG on = 0;
        GetListBrowserNodeAttrs(nd, LBNA_UserData, (ULONG)&t, LBNA_Checked, (ULONG)&on, TAG_DONE);
        if (!t)
            continue;
        t->tick = on != 0 && t->can && t->state != UP_TO_DATE;
        if ((ULONG)nd == cur)
            status(t->part ? (t->state == OTHERS ? "This is another Tachyon than Zorro's; ticked, Zorro's takes its place." : t->part->about) :
                             "Zorro and the programs that come with it");
    }
    buttons();
}

static void show_versions(void)
{
    file_version("PROGDIR:Zorro", "Zorro", have, sizeof(have));
    snprintf(have_text, sizeof(have_text), have[0] ? "Installed: Zorro %s" : "Zorro is not in this drawer", have);
    if (cat.program.version)
        snprintf(latest_text, sizeof(latest_text), "Latest: Zorro %s, %.10s", cat.program.version, cat.date);
    set(G_HAVE, GA_Text, (ULONG)have_text);
    set(G_LATEST, GA_Text, (ULONG)latest_text);
    look_around();
    show_parts();
}

/* the news, in lines that fit */
static void show_notes(void)
{
    const char *p = cat.notes ? cat.notes : "";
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
    set(G_UPDATE, GA_Disabled, working || !ticked());
    set(G_PARTS, GA_Disabled, working);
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
    snprintf(t, sizeof(t), !newer() ? "You have the latest version. Parts can be ticked in the list." :
             "Zorro %s is here. Install puts in what is ticked.", cat.program.version);
    end(ok, t);
}

/* where a program goes that is not here yet */
static const char *home_of(const CatPart *p)
{
    return p->into == INTO_TACHYON ? (there("SYS:Internet") ? "SYS:Internet" : "SYS:") : there("SYS:Tools") ? "SYS:Tools" : "SYS:";
}

/* a new Tachyon, AmiPart, iGame: where? FALSE: nowhere */
static BOOL ask_drawer(const CatPart *p, char *dir, int len)
{
    struct FileRequester *fr;
    BOOL ok = FALSE;
    const char *name = drawer_name(p);
    char t[80];
    snprintf(t, sizeof(t), "Where should the drawer %s go?", name);
    if (!(fr = AllocAslRequestTags(ASL_FileRequest, ASLFR_Window, (ULONG)w, ASLFR_SleepWindow, TRUE,
                                   ASLFR_TitleText, (ULONG)t,
                                   ASLFR_DrawersOnly, TRUE,
                                   ASLFR_InitialDrawer, (ULONG)home_of(p), TAG_DONE)))
        return FALSE;
    if (AslRequest(fr, NULL) && fr->fr_Drawer[0]) {
        snprintf(dir, len, "%s", (char *)fr->fr_Drawer);
        ok = Stricmp(FilePart((STRPTR)dir), (STRPTR)name) ? AddPart((STRPTR)dir, (STRPTR)name, len) : TRUE;
    }
    FreeAslRequest(fr);
    return ok;
}

/* what is ticked: the parts first, then Zorro */
static void do_install(void)
{
    char t[700], nv[16] = "";
    static char dir[CAT_PARTS + 1][200];
    ULONG kb = 0;
    int i, done = 0;
    BOOL zorro = nitems && item[0].tick, ok = TRUE, fonts = FALSE, job[CAT_PARTS + 1];
    if (!ticked())
        return;
    /* what these do not work without */
    for (i = 1; i < nitems; i++) {
        int k;
        for (k = 1; item[i].tick && item[i].part->with && k < nitems; k++)
            if (item[k].can && item[k].state != UP_TO_DATE && word_of(item[i].part->with, item[k].part->id))
                item[k].tick = TRUE;
    }
    strcpy(t, "Install these?\n\n");
    for (i = 0; i < nitems; i++) {
        int n = strlen(t);
        if (!(job[i] = item[i].tick))
            continue;
        kb += ((i ? item[i].part->get.size : cat.program.size) + 1023) / 1024;
        if (i && item[i].part->into == INTO_FONTS)
            fonts = TRUE;
        if (n < 420)
            snprintf(t + n, sizeof(t) - n, "   %.50s %s\n", i ? item[i].part->name : "Zorro", i ? item[i].part->get.version : cat.program.version);
    }
    i = strlen(t);
    snprintf(t + i, sizeof(t) - i, "\n%lu KB to fetch.%s%s", (unsigned long)kb,
             zorro || fonts ? " Zorro closes and opens again.\nIts settings stay." : "",
             zorro ? " The old programs are kept in Zorro-old." : "");
    if (easy(t, "Install|Cancel") != 1 )
        return;
    for (i = 1; i < nitems; i++) {
        dir[i][0] = 0;
        if (job[i] && drawer_name(item[i].part) && item[i].state == NOT_HERE && !ask_drawer(item[i].part, dir[i], sizeof(dir[i])))
            return;
    }
    begin();
    for (i = 1; ok && i < nitems; i++)
        if (job[i]) {
            ok = bring_part(item[i].part, dir[i][0] ? dir[i] : NULL);
            done += ok;
        }
    if (ok && zorro)
        ok = fetch_and_install(nv);
    else if (fonts && done && stop_them())      /* it reads the fonts when it starts */
        start_them();
    if (!ok && done && !cancel) {
        i = strlen(err);
        snprintf(err + i, sizeof(err) - i, "\nWhat came before it is installed.");
    }
    if (zorro)
        snprintf(t, sizeof(t), "Zorro %s is installed%s.", nv, done ? ", and the parts" : "");
    else
        strcpy(t, "Installed.");
    end(ok, t);
}

static void do_package(const char *file)
{
    char t[260], nv[16];
    BOOL ok;
    snprintf(t, sizeof(t), "Install Zorro from this package?\n%.100s\n\nZorro closes and opens again. Its settings stay;\n"
             "the old programs are kept in Zorro-old.", file);
    if (easy(t, "Install|Cancel") != 1)
        return;
    begin();
    ok = install_package(file, nv);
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
        do_package(path);
}

static BOOL open_window(void)
{
    struct Screen *scr = LockPubScreen(NULL);
    if (!scr)
        return FALSE;
    NewList(&notes);
    NewList(&parts);
    strcpy(latest_text, "Latest: not asked yet");
    win = WindowObject,
        WA_Title, (ULONG)"ZorroUpdate",
        WA_PubScreen, (ULONG)scr,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Width, scr->Width < 640 ? scr->Width : 600,
        WA_Height, scr->Height < 360 ? scr->Height - 20 : 340,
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
            LAYOUT_AddChild, gad[G_PARTS] = ListBrowserObject, GA_ID, G_PARTS, GA_RelVerify, TRUE,
                LISTBROWSER_Labels, (ULONG)&parts, LISTBROWSER_ShowSelected, TRUE,
                LISTBROWSER_ColumnInfo, (ULONG)part_cols, LISTBROWSER_ColumnTitles, TRUE,
                LISTBROWSER_HorizontalProp, FALSE,
            End,
            CHILD_WeightedHeight, 50, CHILD_MinHeight, 6 * (scr->Font->ta_YSize + 4),
            LAYOUT_AddChild, gad[G_NOTES] = ListBrowserObject, GA_ID, G_NOTES, GA_ReadOnly, FALSE,
                LISTBROWSER_Labels, (ULONG)&notes, LISTBROWSER_ShowSelected, FALSE,
                LISTBROWSER_HorizontalProp, FALSE,
            End,
            CHILD_WeightedHeight, 50,
            LAYOUT_AddChild, gad[G_GAUGE] = FuelGaugeObject, FUELGAUGE_Min, 0, FUELGAUGE_Max, 100, FUELGAUGE_Level, 0,
                FUELGAUGE_Percent, FALSE, FUELGAUGE_Ticks, 0, End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gad[G_STATUS] = ButtonObject, GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE,
                BUTTON_Transparent, TRUE, BUTTON_Justification, BCJ_LEFT, GA_Text, (ULONG)status_text, End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gad[G_AUTO] = CheckBoxObject, GA_ID, G_AUTO, GA_RelVerify, TRUE,
                GA_Selected, autocheck, GA_Text, (ULONG)"_Look for new versions every week when Zorro starts", End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, gad[G_CHECK] = ButtonObject, GA_ID, G_CHECK, GA_RelVerify, TRUE, GA_Text, (ULONG)"Check _Now", End,
                LAYOUT_AddChild, gad[G_UPDATE] = ButtonObject, GA_ID, G_UPDATE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Install...", End,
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
        case G_UPDATE:  do_install(); break;
        case G_PARTS:   part_clicked(); break;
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
    FreeListBrowserList(&parts);
}

/* ------------------------------------------------------------------ */

static LONG from_shell(LONG *arg)
{
    char nv[16];
    BOOL ok;
    int i;
    if (arg[2])
        ok = install_package((char *)arg[2], nv);
    else if (arg[3])
        ok = restore_old() && file_version("PROGDIR:Zorro", "Zorro", nv, sizeof(nv));
    else {
        if (!check()) {
            Printf((STRPTR)"%s\n", (ULONG)err);
            return RETURN_ERROR;
        }
        if (arg[5]) {
            char dir[200];
            look_around();
            for (i = 1; i < nitems && Stricmp((STRPTR)item[i].part->id, (STRPTR)arg[5]); i++)
                ;
            if (i >= nitems) {
                Printf((STRPTR)"There is no part %s; CHECK shows them.\n", arg[5]);
                return RETURN_ERROR;
            }
            if (!item[i].can || item[i].state == UP_TO_DATE) {
                Printf((STRPTR)"%s: %s\n", (ULONG)item[i].part->name, (ULONG)(item[i].can ? "up to date" : item[i].size));
                return item[i].can ? RETURN_OK : RETURN_ERROR;
            }
            snprintf(dir, sizeof(dir), "%s", arg[6] ? (char *)arg[6] : home_of(item[i].part));
            if (drawer_name(item[i].part) && Stricmp(FilePart((STRPTR)dir), (STRPTR)drawer_name(item[i].part)))
                AddPart((STRPTR)dir, (STRPTR)drawer_name(item[i].part), sizeof(dir));
            ok = bring_part(item[i].part, item[i].state == NOT_HERE ? dir : NULL);
            Printf((STRPTR)"%s%s\n", (ULONG)(ok ? item[i].part->name : err), (ULONG)(ok ? " is installed." : ""));
            return ok ? RETURN_OK : RETURN_ERROR;
        }
        Printf((STRPTR)"Installed: %s\nLatest: %s\n", (ULONG)(have[0] ? have : "-"), (ULONG)cat.program.version);
        if (arg[0]) {
            look_around();
            for (i = 1; i < nitems; i++)
                Printf((STRPTR)"%-12s %-10s here: %-10s %s\n", (ULONG)item[i].part->id, (ULONG)item[i].part->get.version,
                       (ULONG)(item[i].here[0] ? item[i].here : "-"), (ULONG)item[i].part->name);
            return newer() ? RETURN_WARN : RETURN_OK;
        }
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
    LONG arg[7] = { 0, 0, 0, 0, 0, 0, 0 };
    struct RDArgs *rd = NULL;
    struct MsgPort *other;
    LONG rc = RETURN_OK;
    int r;

    if (argc && !(rd = ReadArgs((STRPTR)"CHECK/S,UPDATE/S,FILE/K,RESTORE/S,AUTO/S,PART/K,TO/K", arg, NULL))) {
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

    if (arg[0] || arg[1] || arg[2] || arg[3] || arg[5]) {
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
                        look_around();
                        show = news();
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
            if (cat.program.version)
                show_notes();
            if (r < 0)
                end(FALSE, "");
            else
                status(r > 0 ? "The last update had been cut short; it is finished now." :
                       cat.program.version ? "There is something new. Install puts in what is ticked." :
                       "Check Now asks GitHub for the latest versions.");
            run_window();
        } else if (show)
            rc = RETURN_FAIL;
    }
    net_close();
    if (cat_text) FreeVec(cat_text);
    RemPort(myport);
    DeleteMsgPort(myport);
    zc_close();
    if (rd) FreeArgs(rd);
    return rc;
}
