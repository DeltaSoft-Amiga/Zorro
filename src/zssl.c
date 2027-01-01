/*
 * Zorro - AmiSSL glue for libssh2.
 *
 * AmiSSL is opened on demand (Zorro runs without it; only SFTP needs it),
 * once per task, like bsdsocket.library: the main task browses and the
 * worker transfers, each over its own connection. amisslmaster.library
 * gives every opener a base of its own too, and CloseAmiSSL() closes what
 * was opened through it: shared by two tasks it closes the wrong one, and
 * the last to close hangs.
 */
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <errno.h>
#include <string.h>

#include "zorro.h"
#include "net.h"

#include <libraries/amisslmaster.h>
#include <libraries/amissl.h>
#include <amissl/tags.h>

struct Library *zssl_base(void);
struct Library *zsslext_base(void);
struct Library *zsslmaster_base(void);
#define AMISSLMASTER_BASE_NAME zsslmaster_base()
#define AMISSL_BASE_NAME    zssl_base()
#define AMISSLEXT_BASE_NAME zsslext_base()
#include <proto/amisslmaster.h>
#include <proto/amissl.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

#define BSDSOCKET_BASE_NAME zsock_base()
#include <proto/bsdsocket.h>

#define MAXTASKS 4
static struct {
    struct Task *task;
    struct Library *master, *base, *ext;
} ssl[MAXTASKS];

static int slot(void)
{
    struct Task *me = FindTask(NULL);
    int i;
    for (i = 0; i < MAXTASKS; i++)
        if (ssl[i].task == me)
            return i;
    return -1;
}

struct Library *zssl_base(void)
{
    int i = slot();
    return i >= 0 ? ssl[i].base : NULL;
}

struct Library *zsslext_base(void)
{
    int i = slot();
    return i >= 0 ? ssl[i].ext : NULL;
}

struct Library *zsslmaster_base(void)
{
    int i = slot();
    return i >= 0 ? ssl[i].master : NULL;
}

/* open AmiSSL for the calling task; err gets a reason on failure */
BOOL zssl_open(char *err, ULONG errlen)
{
    struct Task *me = FindTask(NULL);
    struct Library *b = NULL, *x = NULL;
    int i, freei = -1;

    if (slot() >= 0)
        return TRUE;
    if (!zsock_open()) {
        snprintf(err, errlen, "No TCP/IP stack is running (bsdsocket.library)");
        return FALSE;
    }
    Forbid();                           /* taken before the opening, as in net.c */
    for (i = 0; i < MAXTASKS; i++)
        if (!ssl[i].task) { freei = i; ssl[i].task = me; break; }
    Permit();
    if (freei < 0) {
        snprintf(err, errlen, "Too many network tasks");
        return FALSE;
    }
    if (!(ssl[freei].master = OpenLibrary((STRPTR)"amisslmaster.library", AMISSLMASTER_MIN_VERSION))) {
        ssl[freei].task = NULL;
        snprintf(err, errlen, "SFTP needs AmiSSL 5 (amisslmaster.library)");
        return FALSE;
    }
    if (OpenAmiSSLTags(AMISSL_CURRENT_VERSION,
                       AmiSSL_UsesOpenSSLStructs, TRUE,
                       AmiSSL_InitAmiSSL, TRUE,
                       AmiSSL_GetAmiSSLBase, (ULONG)&b,
                       AmiSSL_GetAmiSSLExtBase, (ULONG)&x,
                       AmiSSL_SocketBase, (ULONG)zsock_base(),
                       AmiSSL_ErrNoPtr, (ULONG)&errno,
                       TAG_DONE) != 0 || !b) {
        CloseLibrary(ssl[freei].master);
        ssl[freei].master = NULL;
        ssl[freei].task = NULL;
        snprintf(err, errlen, "AmiSSL could not be opened (version 5.x needed)");
        return FALSE;
    }
    ssl[freei].base = b;
    ssl[freei].ext = x;
    return TRUE;
}

void zssl_close(void)
{
    int i = slot();
    if (i < 0)
        return;
    CloseAmiSSL();                      /* the calling task's instance */
    CloseLibrary(ssl[i].master);
    ssl[i].master = ssl[i].base = ssl[i].ext = NULL;
    ssl[i].task = NULL;                 /* last: now another task may have it */
}

/* ------------------------------------------------------------------ */
/* sockets for libssh2: the calling task's bsdsocket base             */

long zs_recv(int s, void *buf, long len, int flags)
{
    long r = recv(s, buf, len, flags);
    if (r < 0)
        errno = Errno();
    return r;
}

long zs_send(int s, const void *buf, long len, int flags)
{
    long r = send(s, (APTR)buf, len, flags);
    if (r < 0)
        errno = Errno();
    return r;
}

/* Waits like WaitSelect(). Stopped by the user (fileops_abort() sends Ctrl+E): what
 * is under way gets two seconds more, then it counts as a broken connection */
int zs_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv)
{
    fd_set r0, w0, e0;
    struct timeval two = { 2, 0 };
    ULONG sig = SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_E;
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
    if (rc < 0)
        errno = Errno();
    return rc;
}

/* ------------------------------------------------------------------ */
/* OpenSSL functions that libssh2 takes the address of: in AmiSSL      */
/* they are macros, so give them real bodies                           */

static const EVP_CIPHER *w_EVP_aes_128_cbc(void) { return EVP_aes_128_cbc(); }
static const EVP_CIPHER *w_EVP_aes_192_cbc(void) { return EVP_aes_192_cbc(); }
static const EVP_CIPHER *w_EVP_aes_256_cbc(void) { return EVP_aes_256_cbc(); }
static const EVP_CIPHER *w_EVP_aes_128_ctr(void) { return EVP_aes_128_ctr(); }
static const EVP_CIPHER *w_EVP_aes_192_ctr(void) { return EVP_aes_192_ctr(); }
static const EVP_CIPHER *w_EVP_aes_256_ctr(void) { return EVP_aes_256_ctr(); }
static const EVP_CIPHER *w_EVP_aes_128_gcm(void) { return EVP_aes_128_gcm(); }
static const EVP_CIPHER *w_EVP_aes_256_gcm(void) { return EVP_aes_256_gcm(); }
static const EVP_CIPHER *w_EVP_bf_cbc(void) { return EVP_bf_cbc(); }
static const EVP_CIPHER *w_EVP_cast5_cbc(void) { return EVP_cast5_cbc(); }
static const EVP_CIPHER *w_EVP_des_ede3_cbc(void) { return EVP_des_ede3_cbc(); }
static const EVP_CIPHER *w_EVP_rc4(void) { return EVP_rc4(); }
static EVP_PKEY *w_pem_key(BIO *bp, EVP_PKEY **x, pem_password_cb *cb, void *u)
{
    return PEM_read_bio_PrivateKey(bp, x, cb, u);
}

#undef EVP_aes_128_cbc
const EVP_CIPHER *EVP_aes_128_cbc(void) { return w_EVP_aes_128_cbc(); }
#undef EVP_aes_192_cbc
const EVP_CIPHER *EVP_aes_192_cbc(void) { return w_EVP_aes_192_cbc(); }
#undef EVP_aes_256_cbc
const EVP_CIPHER *EVP_aes_256_cbc(void) { return w_EVP_aes_256_cbc(); }
#undef EVP_aes_128_ctr
const EVP_CIPHER *EVP_aes_128_ctr(void) { return w_EVP_aes_128_ctr(); }
#undef EVP_aes_192_ctr
const EVP_CIPHER *EVP_aes_192_ctr(void) { return w_EVP_aes_192_ctr(); }
#undef EVP_aes_256_ctr
const EVP_CIPHER *EVP_aes_256_ctr(void) { return w_EVP_aes_256_ctr(); }
#undef EVP_aes_128_gcm
const EVP_CIPHER *EVP_aes_128_gcm(void) { return w_EVP_aes_128_gcm(); }
#undef EVP_aes_256_gcm
const EVP_CIPHER *EVP_aes_256_gcm(void) { return w_EVP_aes_256_gcm(); }
#undef EVP_bf_cbc
const EVP_CIPHER *EVP_bf_cbc(void) { return w_EVP_bf_cbc(); }
#undef EVP_cast5_cbc
const EVP_CIPHER *EVP_cast5_cbc(void) { return w_EVP_cast5_cbc(); }
#undef EVP_des_ede3_cbc
const EVP_CIPHER *EVP_des_ede3_cbc(void) { return w_EVP_des_ede3_cbc(); }
#undef EVP_rc4
const EVP_CIPHER *EVP_rc4(void) { return w_EVP_rc4(); }
#undef PEM_read_bio_PrivateKey
EVP_PKEY *PEM_read_bio_PrivateKey(BIO *bp, EVP_PKEY **x, pem_password_cb *cb, void *u)
{
    return w_pem_key(bp, x, cb, u);
}

/* libnix has no difftime(); libssh2 uses it for its timeouts */
#include <time.h>
double difftime(time_t a, time_t b)
{
    return (double)(LONG)(a - b);
}
/* its only sum with them is seconds * 1000: whole numbers. The C library's
 * way would have all of Zorro open a mathematics library for it */
double __muldf3(double a, double b)
{
    return (double)((LONG)a * (LONG)b);
}
