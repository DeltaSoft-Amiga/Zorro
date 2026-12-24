/*
 * Zorro - loads Zorro.sftp and Zorro.smb when a server of that kind is
 * first opened, and calls them (see mod/modapi.h). They stay until Zorro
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
#include "mod/modapi.h"

extern struct UtilityBase *UtilityBase;
extern const char *__ctype_ptr;
extern int *__errno;                    /* (a variable in libnix, not a function) */

/* the addresses only: whatever the functions really are */
#define X(name) extern char imp_##name[] __asm__("_" #name);
#include "mod/imp_sftp.h"
#undef X
#define X(name) extern char imb_##name[] __asm__("_" #name);
#include "mod/imp_smb.h"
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

static struct {
    const char *name;
    const APTR *fn;
    ULONG nfn;
    BPTR  seg;
    APTR *ex;
} mods[2] = {
    { "Zorro.sftp", sftp_fn, sizeof(sftp_fn) / sizeof(APTR), 0, NULL },
    { "Zorro.smb",  smb_fn,  sizeof(smb_fn) / sizeof(APTR), 0, NULL },
};
enum { M_SFTP, M_SMB };

static struct SignalSemaphore modsem;
static char progdir[256];

/* main task, before any other: a worker may have no PROGDIR: */
void netmod_setup(void)
{
    BPTR l = GetProgramDir();
    InitSemaphore(&modsem);
    if (!l || !NameFromLock(l, progdir, sizeof(progdir)))
        strcpy(progdir, "PROGDIR:");
}

/* at the end, when no other task of Zorro runs */
void netmod_cleanup(void)
{
    int i;
    for (i = 0; i < 2; i++)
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

/* Everything but "open" gets what "open" returned: the file is loaded */
#define CALL(m, x, type) ((type)mods[m].ex[x])

#define PROTO(M, p, T) \
struct T *p##_open(ZUrl *u, char *err, ULONG errlen) \
{ return load(M, err, errlen) ? CALL(M, ZX_OPEN, struct T *(*)(ZUrl *, char *, ULONG))(u, err, errlen) : NULL; } \
void p##_close(struct T *s) { CALL(M, ZX_CLOSE, void (*)(struct T *))(s); } \
LONG p##_list(struct T *s, const char *path, ZListing *l, char *err, ULONG errlen) \
{ return CALL(M, ZX_LIST, LONG (*)(struct T *, const char *, ZListing *, char *, ULONG))(s, path, l, err, errlen); } \
LONG p##_stat(struct T *s, const char *path, BOOL *dir, ULONG *size) \
{ return CALL(M, ZX_STAT, LONG (*)(struct T *, const char *, BOOL *, ULONG *))(s, path, dir, size); } \
LONG p##_get(struct T *s, const char *path, BPTR out, LONG *utc, volatile BOOL *abort, volatile ULONG *bytes) \
{ return CALL(M, ZX_GET, LONG (*)(struct T *, const char *, BPTR, LONG *, volatile BOOL *, volatile ULONG *))(s, path, out, utc, abort, bytes); } \
LONG p##_put(struct T *s, const char *path, BPTR in, LONG utc, volatile BOOL *abort, volatile ULONG *bytes) \
{ return CALL(M, ZX_PUT, LONG (*)(struct T *, const char *, BPTR, LONG, volatile BOOL *, volatile ULONG *))(s, path, in, utc, abort, bytes); } \
LONG p##_op(struct T *s, int op, const char *a, const char *b) \
{ return CALL(M, ZX_OP, LONG (*)(struct T *, int, const char *, const char *))(s, op, a, b); } \
void p##_errtext(struct T *s, char *buf, ULONG len) \
{ CALL(M, ZX_ERRTEXT, void (*)(struct T *, char *, ULONG))(s, buf, len); } \
BOOL p##_lost(struct T *s) { return CALL(M, ZX_LOST, BOOL (*)(struct T *))(s); }

PROTO(M_SFTP, sftp, ZSftp)
PROTO(M_SMB, smb, ZSmb)

/* AmiSSL of the calling task */
void zssl_close(void)
{
    if (mods[M_SFTP].ex)
        CALL(M_SFTP, ZX_SSLCLOSE, void (*)(void))();
}
