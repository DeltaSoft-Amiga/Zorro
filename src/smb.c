/*
 * Zorro - SMB2/SMB3 (Windows shares, Samba, NAS) with libsmb2.
 *
 * Addresses: smb://[domain;]user@server[:port]/share/folder
 * smb://server/ lists the server's shares. A ZSmb is connected to one
 * share at a time; going to another share connects again.
 *
 * Every task opens its own connection: libsmb2 uses the task's own
 * bsdsocket.library base (zsock_base()). It was written for a C library
 * whose fcntl() and select() work on sockets: zsmb_fcntl() and
 * zsmb_select() below stand in for them (tools/build-libsmb2.sh).
 *
 * Names on the server are UTF-8; Zorro shows Latin-1.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>

#include "zorro.h"
#include "net.h"

struct Library *zsock_base(void);
#define BSDSOCKET_BASE_NAME zsock_base()
#include <proto/bsdsocket.h>
#include <sys/ioctl.h>

#include <stdint.h>
#include <time.h>
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-share-enum.h>
#include <smb2/libsmb2-raw.h>

#define CHUNK        65536
#define SMB_TIMEOUT  30                 /* seconds */
#define EPOCH_DIFF   252460800          /* 1970-01-01 .. 1978-01-01 in seconds */

typedef struct ZSmb {
    struct smb2_context *ctx;
    char share[128];                    /* connected to, "" = none */
    ZUrl url;
    char err[200];
    BOOL lost;
} ZSmb;

/* ------------------------------------------------------------------ */
/* what libsmb2 needs of the C library                                 */

int zsmb_fcntl(int fd, int cmd, ...)
{
    va_list ap;
    LONG arg;
    va_start(ap, cmd);
    arg = va_arg(ap, LONG);
    va_end(ap);
    if (cmd == F_GETFL)
        return 0;
    if (cmd == F_SETFL) {
        LONG on = (arg & O_NONBLOCK) != 0;
        return IoctlSocket(fd, FIONBIO, (char *)&on);
    }
    return 0;
}

/* Waits like WaitSelect(). Stopped by the user (fileops_abort() sends Ctrl+E): what
 * is under way gets two seconds more, then it counts as a broken connection */
int zsmb_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv)
{
    fd_set r0, w0, e0;
    struct timeval two = { 2, 0 };
    ULONG sig = SIGBREAKF_CTRL_E;
    int rc;
    if (r) r0 = *r;
    if (w) w0 = *w;
    if (e) e0 = *e;
    if (net_stopping()) {
        sig &= ~SIGBREAKF_CTRL_E;
        if (!tv || tv->tv_sec >= 2)
            tv = &two;
    }
    rc = WaitSelect(n, r, w, e, (APTR)tv, &sig);
    if (rc <= 0 && (sig & SIGBREAKF_CTRL_E)) {
        if (r) *r = r0;
        if (w) *w = w0;
        if (e) *e = e0;
        sig = 0;
        rc = WaitSelect(n, r, w, e, (APTR)&two, &sig);
    }
    if (rc <= 0 && net_stopping()) {
        errno = ECONNABORTED;
        return -1;
    }
    return rc;
}

/* libnix has no random(): libsmb2 uses it for client challenges and
 * GUIDs, seeded from the clock in init.c; xorshift is good enough there */
static ULONG rstate = 0x2545F491;

void srandom(unsigned int seed)
{
    struct DateStamp ds;
    DateStamp(&ds);
    rstate = seed ^ (ds.ds_Tick << 16) ^ ds.ds_Minute ^ (ULONG)FindTask(NULL);
    if (!rstate)
        rstate = 0x2545F491;
}

long random(void)
{
    rstate ^= rstate << 13;
    rstate ^= rstate >> 17;
    rstate ^= rstate << 5;
    return (long)(rstate & 0x7FFFFFFF);
}

/* ------------------------------------------------------------------ */

static void set_err(ZSmb *z, const char *what)
{
    const char *e = z->ctx ? smb2_get_error(z->ctx) : "";
    snprintf(z->err, sizeof(z->err), "%s%s%s", what, e && *e ? ": " : "", e ? e : "");
    /* the socket went away: everything after this fails too */
    if (e && (strstr(e, "socket") || strstr(e, "Socket") || strstr(e, "timed out") ||
              strstr(e, "Timeout") || strstr(e, "CIRCUIT_CLOSED") || strstr(e, "SHUTDOWN") ||
              strstr(e, "smb2_service") || strstr(e, "Poll failed") || strstr(e, "IO_TIMEOUT")))
        z->lost = TRUE;
}

void smb_errtext(ZSmb *z, char *buf, ULONG len)
{
    xstrlcpy(buf, z->err, len);
}

BOOL smb_lost(ZSmb *z)
{
    return z->lost;
}

/* "/share/a/b" -> share "share", rest "a/b" (UTF-8) */
static void split(const char *path, char *share, ULONG slen, char *rest, ULONG rlen)
{
    const char *p = path, *s;
    char tmp[ZPATH_MAX * 2];
    while (*p == '/')
        p++;
    s = strchr(p, '/');
    if (!s)
        s = p + strlen(p);
    if ((ULONG)(s - p) >= slen)
        s = p + slen - 1;
    memcpy(share, p, s - p);
    share[s - p] = 0;
    while (*s == '/')
        s++;
    net_to_utf8(s, tmp, sizeof(tmp));
    xstrlcpy(rest, tmp, rlen);
}

static void drop(ZSmb *z)
{
    if (z->ctx) {
        if (z->share[0] && !z->lost)
            smb2_disconnect_share(z->ctx);
        smb2_destroy_context(z->ctx);
    }
    z->ctx = NULL;
    z->share[0] = 0;
}

/* a connection to share ("IPC$" for the list of shares) */
static BOOL use_share(ZSmb *z, const char *share)
{
    char host[140], user[64], *semi;
    const char *dom = NULL, *usr;

    if (z->ctx && !z->lost && !Stricmp((STRPTR)z->share, (STRPTR)share))
        return TRUE;
    drop(z);
    z->lost = FALSE;
    if (!zsock_open()) {
        snprintf(z->err, sizeof(z->err), "No TCP/IP stack is running (bsdsocket.library)");
        return FALSE;
    }
    /* bsdsocket reports errors through errno for libsmb2 */
    SetErrnoPtr(&errno, sizeof(errno));
    if (!(z->ctx = smb2_init_context())) {
        snprintf(z->err, sizeof(z->err), "Not enough memory");
        return FALSE;
    }
    smb2_set_timeout(z->ctx, SMB_TIMEOUT);
    smb2_set_security_mode(z->ctx, SMB2_NEGOTIATE_SIGNING_ENABLED);

    /* DOMAIN;user, and anonymous means a guest login */
    xstrlcpy(user, z->url.user, sizeof(user));
    usr = user;
    if ((semi = strchr(user, ';'))) {
        *semi = 0;
        dom = user;
        usr = semi + 1;
    }
    if (!strcmp(usr, "anonymous"))
        usr = "Guest";
    if (!Stricmp((STRPTR)usr, (STRPTR)"guest") && !z->url.pass[0])
        /* a guest session has no key to sign with, but SMB 3.1.1 signs
         * every tree connect: Samba then refuses the share */
        smb2_set_version(z->ctx, SMB2_VERSION_0302);
    smb2_set_user(z->ctx, usr);
    smb2_set_password(z->ctx, z->url.pass);
    if (dom)
        smb2_set_domain(z->ctx, dom);
    smb2_set_workstation(z->ctx, "AMIGA");

    if (z->url.port && z->url.port != 445)
        snprintf(host, sizeof(host), "%s:%u", z->url.host, (unsigned)z->url.port);
    else
        xstrlcpy(host, z->url.host, sizeof(host));
    DBG("smb connect %s %s as %s", host, share, usr);
    if (smb2_connect_share(z->ctx, host, share, usr) < 0) {
        const char *e = smb2_get_error(z->ctx);
        DBG("smb connect failed: %s", e);
        if (e && (strstr(e, "LOGON_FAILURE") || strstr(e, "ACCESS_DENIED") ||
                  strstr(e, "Logon") || strstr(e, "logon")))
            snprintf(z->err, sizeof(z->err), "Login failed: %s", e);
        else
            snprintf(z->err, sizeof(z->err), "Cannot connect to %s: %s", share[0] == 'I' && !strcmp(share, "IPC$") ? z->url.host : share, e ? e : "");
        smb2_destroy_context(z->ctx);
        z->ctx = NULL;
        return FALSE;
    }
    xstrlcpy(z->share, share, sizeof(z->share));
    return TRUE;
}

ZSmb *smb_open(ZUrl *u, char *err, ULONG errlen)
{
    ZSmb *z;
    char share[128], rest[8];
    if (!(z = AllocVec(sizeof(ZSmb), MEMF_ANY | MEMF_CLEAR))) {
        snprintf(err, errlen, "Not enough memory");
        return NULL;
    }
    z->url = *u;
    /* connect now, to find out about the login */
    split(u->path, share, sizeof(share), rest, sizeof(rest));
    if (!use_share(z, share[0] ? share : "IPC$")) {
        xstrlcpy(err, z->err, errlen);
        smb_close(z);
        return NULL;
    }
    return z;
}

void smb_close(ZSmb *z)
{
    if (!z)
        return;
    drop(z);
    memset(z->url.pass, 0, sizeof(z->url.pass));
    FreeVec(z);
}

/* ------------------------------------------------------------------ */
/* operations                                                          */

static LONG list_shares(ZSmb *z, ZListing *l)
{
    struct smb2_share_enum_reply *rep;
    ULONG i;
    if (!use_share(z, "IPC$"))
        return l->error = ERROR_OBJECT_NOT_FOUND;
    if (!(rep = smb2_share_enum_sync(z->ctx, SMB2_SHARE_INFO_1))) {
        set_err(z, "Cannot list the shares");
        return l->error = ERROR_OBJECT_NOT_FOUND;
    }
    for (i = 0; i < rep->entries_read; i++) {
        struct smb2_share_info_1 *s = &rep->share_info.info_1[i];
        char name[128];
        /* folders only: no printers, no IPC$ or hidden admin shares */
        if ((s->type & 3) != SMB2_SHARE_TYPE_DISKTREE || (s->type & SMB2_SHARE_TYPE_HIDDEN) ||
            !s->netname || !s->netname[0] || s->netname[strlen(s->netname) - 1] == '$')
            continue;
        net_from_utf8(s->netname, name, sizeof(name));
        rem_listing_add(l, name, TRUE, 0, 0);
    }
    smb2_free_data(z->ctx, rep);
    return l->error;
}

LONG smb_list(ZSmb *z, const char *path, ZListing *l, char *err, ULONG errlen)
{
    char share[128], rest[ZPATH_MAX * 2], name[256];
    struct smb2dir *d;
    struct smb2dirent *de;

    if (!rem_listing_begin(l))
        return l->error;
    split(path, share, sizeof(share), rest, sizeof(rest));
    if (!share[0]) {
        if (list_shares(z, l))
            xstrlcpy(err, z->err, errlen);
        return l->error;
    }
    if (!use_share(z, share)) {
        xstrlcpy(err, z->err, errlen);
        return l->error = ERROR_OBJECT_NOT_FOUND;
    }
    if (!(d = smb2_opendir(z->ctx, rest))) {
        set_err(z, "Cannot open folder");
        xstrlcpy(err, z->err, errlen);
        return l->error = ERROR_OBJECT_NOT_FOUND;
    }
    while ((de = smb2_readdir(z->ctx, d))) {
        BOOL dir = de->st.smb2_type == SMB2_TYPE_DIRECTORY;
        LONG t;
        if (!strcmp(de->name, ".") || !strcmp(de->name, ".."))
            continue;
        t = de->st.smb2_mtime > EPOCH_DIFF ? (LONG)(de->st.smb2_mtime - EPOCH_DIFF) : 0;
        net_from_utf8(de->name, name, sizeof(name));
        rem_listing_add(l, name, dir, de->st.smb2_size > 0xFFFFFFFFULL ? 0xFFFFFFFF : (ULONG)de->st.smb2_size, t);
        if (de->st.smb2_type == SMB2_TYPE_LINK && l->count)
            l->ent[l->count - 1]->flags |= ZEF_LINK;
    }
    smb2_closedir(z->ctx, d);
    return l->error;
}

LONG smb_stat(ZSmb *z, const char *path, BOOL *dir, ULONG *size, ULONG *when)
{
    char share[128], rest[ZPATH_MAX * 2];
    struct smb2_stat_64 st;
    if (when)
        *when = 0;
    split(path, share, sizeof(share), rest, sizeof(rest));
    if (!share[0] || !rest[0]) {            /* the server, or a share */
        *dir = TRUE;
        *size = 0;
        return share[0] && !use_share(z, share) ? ERROR_OBJECT_NOT_FOUND : 0;
    }
    if (!use_share(z, share))
        return ERROR_OBJECT_NOT_FOUND;
    if (smb2_stat(z->ctx, rest, &st) < 0) {
        set_err(z, "Cannot read");
        return ERROR_OBJECT_NOT_FOUND;
    }
    *dir = st.smb2_type == SMB2_TYPE_DIRECTORY;
    *size = st.smb2_size > 0xFFFFFFFFULL ? 0xFFFFFFFF : (ULONG)st.smb2_size;
    if (when)
        *when = (ULONG)st.smb2_mtime;
    return 0;
}

/* patched into libsmb2: third_party/libsmb2/write-time.patch */
int smb2_set_write_time(struct smb2_context *smb2, struct smb2fh *fh, time_t secs);

/* utc: the file's date, seconds since 1978 (NULL: not wanted) */
LONG smb_get(ZSmb *z, const char *path, BPTR out, ULONG from, LONG *utc, volatile BOOL *abort, volatile ULONG *bytes)
{
    char share[128], rest[ZPATH_MAX * 2];
    struct smb2fh *fh;
    UBYTE *buf;
    LONG err = 0, n = 0, chunk, most;

    split(path, share, sizeof(share), rest, sizeof(rest));
    if (!use_share(z, share))
        return ERROR_OBJECT_NOT_FOUND;
    chunk = smb2_get_max_read_size(z->ctx);
    if (chunk <= 0 || chunk > CHUNK)
        chunk = CHUNK;
    most = chunk;
    if (!(buf = AllocVec(chunk, MEMF_ANY)))
        return ERROR_NO_FREE_STORE;
    if (!(fh = smb2_open(z->ctx, rest, O_RDONLY))) {
        set_err(z, "Cannot open");
        FreeVec(buf);
        return ERROR_OBJECT_NOT_FOUND;
    }
    {
        /* read up to the size: no request past the end, which some
         * servers answer badly, and one round trip less */
        struct smb2_stat_64 st;
        uint64_t left = ~0ULL;
        BOOL sized = FALSE;
        if (smb2_fstat(z->ctx, fh, &st) >= 0) {
            left = st.smb2_size;
            sized = TRUE;
            if (utc && st.smb2_mtime > EPOCH_DIFF)
                *utc = (LONG)(st.smb2_mtime - EPOCH_DIFF);
        }
        if (from) {
            if (!sized || from > left || smb2_lseek(z->ctx, fh, from, SEEK_SET, NULL) < 0) {
                smb2_close(z->ctx, fh);
                FreeVec(buf);
                return ERROR_SEEK_ERROR;
            }
            left -= from;
        }
        while (!*abort && left > 0 && (chunk = net_chunk(most)) > 0 &&
               (n = smb2_read(z->ctx, fh, buf, left < (uint64_t)chunk ? (ULONG)left : (ULONG)chunk)) > 0) {
            if (Write(out, buf, n) != n) {
                err = IoErr();
                break;
            }
            *bytes += n;
            left -= n;
            net_pace(n);
        }
        if (sized && left > 0 && !n && !err && !*abort) {
            snprintf(z->err, sizeof(z->err), "Download failed: the file ended early");
            err = ERROR_READ_PROTECTED;
        }
    }
    if (!err && !*abort && n < 0) {
        set_err(z, "Download failed");
        err = ERROR_READ_PROTECTED;
    }
    if (!z->lost)                       /* (else another half minute; drop() frees it) */
        smb2_close(z->ctx, fh);
    FreeVec(buf);
    return *abort ? ERROR_BREAK : err;
}

LONG smb_put(ZSmb *z, const char *path, BPTR in, LONG utc, volatile BOOL *abort, volatile ULONG *bytes)
{
    char share[128], rest[ZPATH_MAX * 2];
    struct smb2fh *fh;
    UBYTE *buf;
    LONG err = 0, n = 0, chunk;

    split(path, share, sizeof(share), rest, sizeof(rest));
    if (!share[0] || !rest[0])
        return ERROR_WRITE_PROTECTED;
    if (!use_share(z, share))
        return ERROR_OBJECT_NOT_FOUND;
    chunk = smb2_get_max_write_size(z->ctx);
    if (chunk <= 0 || chunk > CHUNK)
        chunk = CHUNK;
    if (!(buf = AllocVec(chunk, MEMF_ANY)))
        return ERROR_NO_FREE_STORE;
    if (!(fh = smb2_open(z->ctx, rest, O_WRONLY | O_CREAT | O_TRUNC))) {
        set_err(z, "Cannot create");
        FreeVec(buf);
        return ERROR_WRITE_PROTECTED;
    }
    while (!*abort && (n = Read(in, buf, net_chunk(chunk))) > 0) {
        UBYTE *p = buf;
        while (n > 0) {
            LONG w = smb2_write(z->ctx, fh, p, n);
            if (w <= 0) {
                set_err(z, "Upload failed");
                err = ERROR_WRITE_PROTECTED;
                break;
            }
            p += w;
            n -= w;
            *bytes += w;
            net_pace(w);
        }
        if (err)
            break;
    }
    if (n < 0 && !err)
        err = IoErr();
    if (utc > 0 && !err && !*abort)     /* a server may refuse: no error */
        smb2_set_write_time(z->ctx, fh, (time_t)((ULONG)utc + EPOCH_DIFF));
    if (!z->lost && smb2_close(z->ctx, fh) < 0 && !err && !*abort) {
        set_err(z, "Upload failed");
        err = ERROR_WRITE_PROTECTED;
    }
    FreeVec(buf);
    return *abort ? ERROR_BREAK : err;
}

LONG smb_op(ZSmb *z, int op, const char *a, const char *b)
{
    char share[128], rest[ZPATH_MAX * 2], share2[128], rest2[ZPATH_MAX * 2];
    int rc = -1;
    split(a, share, sizeof(share), rest, sizeof(rest));
    if (!share[0] || !rest[0]) {
        snprintf(z->err, sizeof(z->err), "Shares cannot be changed from here");
        return ERROR_WRITE_PROTECTED;
    }
    if (!use_share(z, share))
        return ERROR_OBJECT_NOT_FOUND;
    switch (op) {
    case SOP_MKDIR:  rc = smb2_mkdir(z->ctx, rest); break;
    case SOP_DELETE: rc = smb2_unlink(z->ctx, rest); break;
    case SOP_RMDIR:  rc = smb2_rmdir(z->ctx, rest); break;
    case SOP_RENAME:
        split(b, share2, sizeof(share2), rest2, sizeof(rest2));
        if (Stricmp((STRPTR)share, (STRPTR)share2)) {
            snprintf(z->err, sizeof(z->err), "Cannot move between shares");
            return ERROR_NOT_IMPLEMENTED;
        }
        rc = smb2_rename(z->ctx, rest, rest2);
        break;
    }
    if (rc < 0) {
        set_err(z, op == SOP_MKDIR ? "Cannot create folder" : op == SOP_RENAME ? "Cannot rename" : "Cannot delete");
        return ERROR_WRITE_PROTECTED;
    }
    return 0;
}
