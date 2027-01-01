/*
 * Zorro - loads Zorro.sftp and Zorro.smb when a server of that kind is
 * first opened, and Zorro.text when a name in another alphabet is first seen, and calls them (see mod/modapi.h). They stay until Zorro
 * ends: any of its tasks may have a connection open.
 */
#include <dos/dos.h>
#include <exec/semaphores.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

#include "zorro.h"
#include "net.h"
#include "utext.h"
#include "fileops.h"
#include "desktop.h"
#include "conn.h"
#include "mod/modapi.h"

extern struct UtilityBase *UtilityBase;
extern struct GfxBase *GfxBase;
extern const char *__ctype_ptr;
extern int *__errno;                    /* (a variable in libnix, not a function) */

/* the addresses only: whatever the functions really are */
#define X(name) extern char imp_##name[] __asm__("_" #name);
#include "mod/imp_sftp.h"
#undef X
#define X(name) extern char imb_##name[] __asm__("_" #name);
#include "mod/imp_smb.h"
#undef X

#define X(name) extern char imt_##name[] __asm__("_" #name);
#include "mod/imp_text.h"
#undef X

#define X(name) extern char imw_##name[] __asm__("_" #name);
#include "mod/imp_tools.h"
#undef X

static const APTR sftp_fn[] = {
#define X(name) imp_##name,
#include "mod/imp_sftp.h"
#undef X
};
static const APTR smb_fn[] = {
#define X(name) imb_##name,
#include "mod/imp_smb.h"
#undef X
};
static const APTR text_fn[] = {
#define X(name) imt_##name,
#include "mod/imp_text.h"
#undef X
};
static const APTR tools_fn[] = {
#define X(name) imw_##name,
#include "mod/imp_tools.h"
#undef X
};

static struct {
    const char *name;
    const APTR *fn;
    ULONG nfn;
    BPTR  seg;
    APTR *ex;
} mods[4] = {
    { "Zorro.sftp", sftp_fn, sizeof(sftp_fn) / sizeof(APTR), 0, NULL },
    { "Zorro.smb",  smb_fn,  sizeof(smb_fn) / sizeof(APTR), 0, NULL },
    { "Zorro.text", text_fn, sizeof(text_fn) / sizeof(APTR), 0, NULL },
    { "Zorro.tools", tools_fn, sizeof(tools_fn) / sizeof(APTR), 0, NULL },
};
enum { M_SFTP, M_SMB, M_TEXT, M_TOOLS };

static struct SignalSemaphore modsem;
static char progdir[256];
static struct Task *maintask;

/* main task, before any other: a worker may have no PROGDIR: */
void netmod_setup(void)
{
    BPTR l = GetProgramDir();
    InitSemaphore(&modsem);
    maintask = FindTask(NULL);
    if (!l || !NameFromLock(l, progdir, sizeof(progdir)))
        strcpy(progdir, "PROGDIR:");
}

/* at the end, when no other task of Zorro runs */
void netmod_cleanup(void)
{
    int i;
    for (i = 0; i < 4; i++)
        if (mods[i].seg) {
            mods[i].ex = NULL;
            UnLoadSeg(mods[i].seg);
            mods[i].seg = 0;
        }
}

static BOOL load(int m, char *err, ULONG errlen)
{
    char path[300];
    BOOL ok = FALSE;

    ObtainSemaphore(&modsem);
    if (mods[m].ex) {
        ReleaseSemaphore(&modsem);
        return TRUE;
    }
    xstrlcpy(path, progdir, sizeof(path));
    AddPart(path, mods[m].name, sizeof(path));
    if (!(mods[m].seg = LoadSeg(path))) {
        if (IoErr() == ERROR_NO_FREE_STORE)
            snprintf(err, errlen, "Not enough memory to load %s", mods[m].name);
        else
            snprintf(err, errlen, "%s is missing: this file belongs next to Zorro", mods[m].name);
    } else {
        struct ZModHead *h = (struct ZModHead *)((ULONG *)BADDR(mods[m].seg) + 1);
        struct ZModImp *imp;
        ULONG n = mods[m].nfn;
        if (h->magic != ZMOD_MAGIC || h->api != ZMOD_API || strcmp(h->build, ZORRO_VERSION))
            snprintf(err, errlen, "%s is of another version of Zorro (this is " ZORRO_VERSION ")", mods[m].name);
        else if (!(imp = AllocVec(sizeof(*imp) + n * sizeof(APTR), MEMF_ANY)))
            snprintf(err, errlen, "Not enough memory");
        else {
            imp->size = n;
            imp->sys = SysBase;
            imp->dos = DOSBase;
            imp->util = UtilityBase;
            imp->gfx = GfxBase;
            imp->ctype = __ctype_ptr;
            imp->err = __errno;
            CopyMem((APTR)mods[m].fn, imp->fn, n * sizeof(APTR));
            if ((mods[m].ex = h->init(imp)))
                ok = TRUE;
            else
                snprintf(err, errlen, "%s does not fit this Zorro", mods[m].name);
            FreeVec(imp);
        }
        if (!ok) {
            UnLoadSeg(mods[m].seg);
            mods[m].seg = 0;
        }
    }
    ReleaseSemaphore(&modsem);
    return ok;
}

APTR *netmod_text_loaded(void)
{
    return mods[M_TEXT].ex;
}

/* Only the main task loads it, once: a file that is not there is not looked
 * for with every name; for want of memory it is tried again later */
APTR *netmod_text(void)
{
    static BOOL failed;
    static ULONG had;
    char err[120];
    if (mods[M_TEXT].ex || failed || FindTask(NULL) != maintask)
        return mods[M_TEXT].ex;
    if (had && AvailMem(MEMF_ANY) < had + (64UL << 10))
        return NULL;
    if (!load(M_TEXT, err, sizeof(err))) {
        if (!strncmp(err, "Not enough", 10))
            had = AvailMem(MEMF_ANY);
        else
            failed = TRUE;
    }
    return mods[M_TEXT].ex;
}

/* Everything but "open" gets what "open" returned: the file is loaded */
#define CALL(m, x, type) ((type)mods[m].ex[x])

#define PROTO(M, p, T) \
struct T *p##_open(ZUrl *u, char *err, ULONG errlen) \
{ return load(M, err, errlen) ? CALL(M, ZX_OPEN, struct T *(*)(ZUrl *, char *, ULONG))(u, err, errlen) : NULL; } \
void p##_close(struct T *s) { CALL(M, ZX_CLOSE, void (*)(struct T *))(s); } \
LONG p##_list(struct T *s, const char *path, ZListing *l, char *err, ULONG errlen) \
{ return CALL(M, ZX_LIST, LONG (*)(struct T *, const char *, ZListing *, char *, ULONG))(s, path, l, err, errlen); } \
LONG p##_stat(struct T *s, const char *path, BOOL *dir, ULONG *size, ULONG *when) \
{ return CALL(M, ZX_STAT, LONG (*)(struct T *, const char *, BOOL *, ULONG *, ULONG *))(s, path, dir, size, when); } \
LONG p##_get(struct T *s, const char *path, BPTR out, ULONG from, LONG *utc, volatile BOOL *abort, volatile ULONG *bytes) \
{ return CALL(M, ZX_GET, LONG (*)(struct T *, const char *, BPTR, ULONG, LONG *, volatile BOOL *, volatile ULONG *))(s, path, out, from, utc, abort, bytes); } \
LONG p##_put(struct T *s, const char *path, BPTR in, LONG utc, volatile BOOL *abort, volatile ULONG *bytes) \
{ return CALL(M, ZX_PUT, LONG (*)(struct T *, const char *, BPTR, LONG, volatile BOOL *, volatile ULONG *))(s, path, in, utc, abort, bytes); } \
LONG p##_op(struct T *s, int op, const char *a, const char *b) \
{ return CALL(M, ZX_OP, LONG (*)(struct T *, int, const char *, const char *))(s, op, a, b); } \
void p##_errtext(struct T *s, char *buf, ULONG len) \
{ CALL(M, ZX_ERRTEXT, void (*)(struct T *, char *, ULONG))(s, buf, len); } \
BOOL p##_lost(struct T *s) { return CALL(M, ZX_LOST, BOOL (*)(struct T *))(s); }

PROTO(M_SFTP, sftp, ZSftp)
PROTO(M_SMB, smb, ZSmb)

/* The windows of Zorro.tools */
static BOOL tools(char *err, ULONG len)
{
    if (!lb_need()) {
        xstrlcpy(err, "gadgets/listbrowser.gadget 44 is missing.", len);
        return FALSE;
    }
    if (!load(M_TOOLS, err, len))
        return FALSE;
    CALL(M_TOOLS, ZX_ENTER, void (*)(void))();
    return TRUE;
}

static BOOL tools_say(void)
{
    char err[160];
    if (tools(err, sizeof(err)))
        return TRUE;
    gui_message("Zorro", err);
    return FALSE;
}

BOOL rename_window(Pane *p)
{
    return tools_say() && CALL(M_TOOLS, ZX_RENAME, BOOL (*)(Pane *))(p);
}

BOOL rename_batch(Pane *p, const char *tmpl, const char *find, const char *repl, LONG start)
{
    char err[160];
    return tools(err, sizeof(err)) &&
           CALL(M_TOOLS, ZX_RENAMEB, BOOL (*)(Pane *, const char *, const char *, const char *, LONG))(p, tmpl, find, repl, start);
}

void compare_window(void)
{
    if (tools_say())
        CALL(M_TOOLS, ZX_COMPARE, void (*)(void))();
}

BOOL compare_batch(int mode, BOOL sub, BOOL contents, BOOL run, char *result, ULONG len)
{
    return tools(result, len) &&
           CALL(M_TOOLS, ZX_COMPAREB, BOOL (*)(int, BOOL, BOOL, BOOL, char *, ULONG))(mode, sub, contents, run, result, len);
}

int wallpaper_window(char *path, ULONG size)
{
    char err[160];
    return tools(err, sizeof(err)) ? CALL(M_TOOLS, ZX_WALLPAPER, int (*)(char *, ULONG))(path, size) : -1;
}

void wallpaper_reap(void)
{
    if (mods[M_TOOLS].ex)
        CALL(M_TOOLS, ZX_REAP, void (*)(void))();
}

void themes_window(void)
{
    if (tools_say())
        CALL(M_TOOLS, ZX_THEMES, void (*)(void))();
}

void operations_window(BOOL front)
{
    char err[160];
    if (front ? tools_say() : tools(err, sizeof(err)))
        CALL(M_TOOLS, ZX_OPS, void (*)(BOOL))(front);
}

ULONG operations_sigmask(void)
{
    return mods[M_TOOLS].ex ? CALL(M_TOOLS, ZX_OPSSIG, ULONG (*)(void))() : 0;
}

void operations_input(void)
{
    CALL(M_TOOLS, ZX_OPSINPUT, void (*)(void))();
}

void operations_tick(void)
{
    if (mods[M_TOOLS].ex)
        CALL(M_TOOLS, ZX_OPSTICK, void (*)(void))();
}

void operations_close(void)
{
    if (mods[M_TOOLS].ex)
        CALL(M_TOOLS, ZX_OPSCLOSE, void (*)(void))();
}

BOOL conn_window(char *url, ULONG len)
{
    return tools_say() && CALL(M_TOOLS, ZX_CONN, BOOL (*)(char *, ULONG))(url, len);
}

/* AmiSSL of the calling task */
void zssl_close(void)
{
    if (mods[M_SFTP].ex)
        CALL(M_SFTP, ZX_SSLCLOSE, void (*)(void))();
}
