/*
 * Zorro - SFTP over SSH-2 with libssh2 and AmiSSL.
 *
 * Every task opens its own connection (sockets and AmiSSL bases belong to
 * the task that opened them). Host keys are checked against
 * ENVARC:Zorro/known_hosts (OpenSSH format); a new key is shown with its
 * SHA256 fingerprint and remembered only when the user accepts it; a
 * changed key is refused. Authentication: keys in ENVARC:Zorro/ssh/
 * (id_ed25519, id_ecdsa, id_rsa; the password is the passphrase), then
 * password, then keyboard-interactive.
 *
 * Server names are UTF-8; Zorro shows Latin-1 (ISO 8859-1, the Amiga
 * charset), converting both ways.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "zorro.h"
#include "net.h"
#include "conn.h"

#include <libssh2.h>
#include <libssh2_sftp.h>

#define KNOWN_HOSTS   "ENVARC:Zorro/known_hosts"
#define KEYDIR        CONN_KEYS
#define SFTP_TIMEOUT  30000         /* ms */
#define CHUNK         32768
#define EPOCH_DIFF    252460800     /* 1970-01-01 .. 1978-01-01 in seconds */

typedef struct ZSftp {
    LONG sock;
    LIBSSH2_SESSION *ssh;
    LIBSSH2_SFTP *sftp;
    char pass[64];
    char err[200];
    BOOL lost;
} ZSftp;

static BOOL ssh_ready;

/* ------------------------------------------------------------------ */
/* errors                                                              */

static void set_ssh_err(ZSftp *z, const char *what)
{
    char *msg = NULL;
    int e = libssh2_session_last_error(z->ssh, &msg, NULL, 0);
    snprintf(z->err, sizeof(z->err), "%s%s%s", what, msg && *msg ? ": " : "", msg ? msg : "");
    if (e == LIBSSH2_ERROR_SOCKET_SEND || e == LIBSSH2_ERROR_SOCKET_RECV ||
        e == LIBSSH2_ERROR_SOCKET_DISCONNECT || e == LIBSSH2_ERROR_TIMEOUT)
        z->lost = TRUE;
}

static void set_sftp_err(ZSftp *z, const char *what)
{
    static const char *texts[] = {
        "OK", "End of file", "No such file or folder", "Permission denied",
        "Failure", "Bad message", "No connection", "Connection lost",
        "Not supported", "Invalid handle", "No such path", "File already exists",
        "Write protected", "No medium", "No space on file system", "Quota exceeded",
        "Unknown principal", "Lock conflict", "Folder not empty", "Not a folder",
        "Invalid file name", "Link loop"
    };
    ULONG code;
    if (libssh2_session_last_errno(z->ssh) != LIBSSH2_ERROR_SFTP_PROTOCOL) {
        set_ssh_err(z, what);
        return;
    }
    code = libssh2_sftp_last_error(z->sftp);
    snprintf(z->err, sizeof(z->err), "%s: %s", what,
             code < sizeof(texts) / sizeof(texts[0]) ? texts[code] : "Server error");
}

void sftp_errtext(ZSftp *z, char *buf, ULONG len)
{
    xstrlcpy(buf, z->err, len);
}

BOOL sftp_lost(ZSftp *z)
{
    return z->lost;
}

/* ------------------------------------------------------------------ */
/* host keys                                                           */

static void b64(const UBYTE *in, int n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int i, o = 0;
    for (i = 0; i + 2 < n; i += 3) {
        ULONG v = (in[i] << 16) | (in[i + 1] << 8) | in[i + 2];
        out[o++] = t[v >> 18]; out[o++] = t[(v >> 12) & 63];
        out[o++] = t[(v >> 6) & 63]; out[o++] = t[v & 63];
    }
    if (n - i == 1) {
        ULONG v = in[i] << 16;
        out[o++] = t[v >> 18]; out[o++] = t[(v >> 12) & 63];
    } else if (n - i == 2) {
        ULONG v = (in[i] << 16) | (in[i + 1] << 8);
        out[o++] = t[v >> 18]; out[o++] = t[(v >> 12) & 63]; out[o++] = t[(v >> 6) & 63];
    }
    out[o] = 0;                        /* OpenSSH omits the '=' padding */
}

static BOOL check_hostkey(ZSftp *z, const ZUrl *u)
{
    LIBSSH2_KNOWNHOSTS *kh;
    const char *key;
    size_t klen;
    int type, r, ktype;
    struct libssh2_knownhost *found = NULL;
    const char *tname;
    char fp[64] = "SHA256:";
    const UBYTE *hash;
    BOOL ok = FALSE;
    BPTR l;

    if (!(key = libssh2_session_hostkey(z->ssh, &klen, &type))) {
        snprintf(z->err, sizeof(z->err), "The server sent no host key");
        return FALSE;
    }
    switch (type) {
    case LIBSSH2_HOSTKEY_TYPE_RSA:       ktype = LIBSSH2_KNOWNHOST_KEY_SSHRSA;     tname = "RSA"; break;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_256: ktype = LIBSSH2_KNOWNHOST_KEY_ECDSA_256;  tname = "ECDSA"; break;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_384: ktype = LIBSSH2_KNOWNHOST_KEY_ECDSA_384;  tname = "ECDSA"; break;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: ktype = LIBSSH2_KNOWNHOST_KEY_ECDSA_521;  tname = "ECDSA"; break;
    case LIBSSH2_HOSTKEY_TYPE_ED25519:   ktype = LIBSSH2_KNOWNHOST_KEY_ED25519;    tname = "ED25519"; break;
    default:                             ktype = LIBSSH2_KNOWNHOST_KEY_UNKNOWN;    tname = "unknown"; break;
    }
    if ((hash = (const UBYTE *)libssh2_hostkey_hash(z->ssh, LIBSSH2_HOSTKEY_HASH_SHA256)))
        b64(hash, 32, fp + 7);

    if (!(kh = libssh2_knownhost_init(z->ssh)))
        return FALSE;
    libssh2_knownhost_readfile(kh, KNOWN_HOSTS, LIBSSH2_KNOWNHOST_FILE_OPENSSH);
    r = libssh2_knownhost_checkp(kh, u->host, u->port, key, klen,
                                 LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW | ktype,
                                 &found);
    DBG("hostkey %s %s check %d", tname, fp, r);
    if (r == LIBSSH2_KNOWNHOST_CHECK_MATCH)
        ok = TRUE;
    else if (r == LIBSSH2_KNOWNHOST_CHECK_MISMATCH) {
        gui_confirm_hostkey(u->host, tname, fp, TRUE);   /* warning only */
        snprintf(z->err, sizeof(z->err), "The host key of %s has CHANGED - connection refused", u->host);
    } else if (gui_confirm_hostkey(u->host, tname, fp, FALSE)) {
        char hostname[160];
        if (u->port != 22)
            snprintf(hostname, sizeof(hostname), "[%s]:%u", u->host, (unsigned)u->port);
        else
            xstrlcpy(hostname, u->host, sizeof(hostname));
        libssh2_knownhost_addc(kh, hostname, NULL, key, klen, NULL, 0,
                               LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW | ktype, NULL);
        if ((l = CreateDir((STRPTR)"ENVARC:Zorro"))) UnLock(l);
        libssh2_knownhost_writefile(kh, KNOWN_HOSTS, LIBSSH2_KNOWNHOST_FILE_OPENSSH);
        ok = TRUE;
    } else
        snprintf(z->err, sizeof(z->err), "The host key was not accepted");
    libssh2_knownhost_free(kh);
    return ok;
}

/* ------------------------------------------------------------------ */
/* connect and log in                                                  */

static LIBSSH2_USERAUTH_KBDINT_RESPONSE_FUNC(kbd_reply)
{
    ZSftp *z = *(ZSftp **)abstract;
    int i;
    (void)name; (void)name_len; (void)instruction; (void)instruction_len; (void)prompts;
    for (i = 0; i < num_prompts; i++) {
        responses[i].text = strdup(z->pass);
        responses[i].length = strlen(z->pass);
    }
}

/* a key file as the settings name it: an Amiga path, or the name of one in KEYDIR */
static void key_path(const char *s, char *out, ULONG len)
{
    const char *f = strrchr(s, '/');
    if (strchr(s, ':'))
        xstrlcpy(out, s, len);
    else
        snprintf(out, len, KEYDIR "%s", f ? f + 1 : s);
}

static BOOL try_key(ZSftp *z, const ZUrl *u, const char *path)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (!l)
        return FALSE;
    UnLock(l);
    return !libssh2_userauth_publickey_fromfile_ex(z->ssh, u->user, strlen(u->user), NULL, path,
                                                   z->pass[0] ? z->pass : NULL);
}

static BOOL login(ZSftp *z, const ZUrl *u, const ZUrl *as, const SshHost *h)
{
    static const char *keys[] = { "id_ed25519", "id_ecdsa", "id_rsa" };
    const char *methods = libssh2_userauth_list(z->ssh, u->user, strlen(u->user));
    int i;

    if (!methods)
        return libssh2_userauth_authenticated(z->ssh);   /* "none" worked */
    DBG("auth methods: %s", methods);
    if (strstr(methods, "publickey")) {
        /* the ones that were chosen for this server, then the usual ones */
        char name[108], path[160];
        if (conn_key(as, name, sizeof(name))) {
            key_path(name, path, sizeof(path));
            if (try_key(z, u, path))
                return TRUE;
        }
        for (i = 0; i < h->nkeys; i++) {
            key_path(h->key[i], path, sizeof(path));
            if (try_key(z, u, path))
                return TRUE;
        }
        for (i = 0; i < 3; i++) {
            char path[64];
            snprintf(path, sizeof(path), KEYDIR "%s", keys[i]);
            if (try_key(z, u, path))
                return TRUE;
        }
    }
    DBG("auth: password");
    if (strstr(methods, "password") &&
        !libssh2_userauth_password_ex(z->ssh, u->user, strlen(u->user), z->pass, strlen(z->pass), NULL))
        return TRUE;
    DBG("auth: kbd");
    if (strstr(methods, "keyboard-interactive") &&
        !libssh2_userauth_keyboard_interactive_ex(z->ssh, u->user, strlen(u->user), kbd_reply))
        return TRUE;
    snprintf(z->err, sizeof(z->err), "Login failed: user name or password not accepted");
    return FALSE;
}

ZSftp *sftp_open(ZUrl *u, char *err, ULONG errlen)
{
    ZSftp *z;
    ZUrl *as = u;
    SshHost *h;

    if (!zssl_open(err, errlen))
        return NULL;
    if (!ssh_ready) {
        if (libssh2_init(0)) {
            snprintf(err, errlen, "SSH could not be initialised");
            return NULL;
        }
        ssh_ready = TRUE;
    }
    /* the SSH settings may say another server, port and user for this name */
    if (!(h = AllocVec(sizeof(*h) + sizeof(*u), MEMF_ANY)) ||
        !(z = AllocVec(sizeof(ZSftp), MEMF_ANY | MEMF_CLEAR))) {
        FreeVec(h);
        snprintf(err, errlen, "Not enough memory");
        return NULL;
    }
    if (conn_ssh(u, h)) {
        ZUrl *to = (ZUrl *)(h + 1);
        *to = *u;
        memset(to->pass, 0, sizeof(to->pass));
        if (h->host[0]) xstrlcpy(to->host, h->host, sizeof(to->host));
        if (h->port && u->port == 22) to->port = h->port;
        if (h->user[0] && !strcmp(u->user, "anonymous")) xstrlcpy(to->user, h->user, sizeof(to->user));
        xstrlcpy(z->pass, u->pass, sizeof(z->pass));
        u = to;
    } else
        xstrlcpy(z->pass, u->pass, sizeof(z->pass));
    if ((z->sock = net_connect(u->host, u->port, err, errlen)) < 0)
        goto fail;
    if (!(z->ssh = libssh2_session_init_ex(NULL, NULL, NULL, z))) {
        snprintf(err, errlen, "SSH could not be started");
        goto fail;
    }
    /* libssh2 reads until EAGAIN and waits with select(): the socket
     * must be non-blocking; the session API still blocks for us */
    net_nonblock(z->sock, TRUE);
    libssh2_session_set_blocking(z->ssh, 1);
    libssh2_session_set_timeout(z->ssh, SFTP_TIMEOUT);
    /* the fastest choices on a 68k first */
    libssh2_session_method_pref(z->ssh, LIBSSH2_METHOD_CRYPT_CS,
        "aes128-ctr,aes128-gcm@openssh.com,chacha20-poly1305@openssh.com,aes256-ctr,aes256-gcm@openssh.com,aes192-ctr");
    libssh2_session_method_pref(z->ssh, LIBSSH2_METHOD_CRYPT_SC,
        "aes128-ctr,aes128-gcm@openssh.com,chacha20-poly1305@openssh.com,aes256-ctr,aes256-gcm@openssh.com,aes192-ctr");
    if (libssh2_session_handshake(z->ssh, z->sock)) {
        set_ssh_err(z, "SSH handshake failed");
        xstrlcpy(err, z->err, errlen);
        goto fail;
    }
    DBG("ssh crypt %s", libssh2_session_methods(z->ssh, LIBSSH2_METHOD_CRYPT_CS));
    if (!check_hostkey(z, u) || !login(z, u, as, h)) {
        xstrlcpy(err, z->err, errlen);
        goto fail;
    }
    DBG("ssh logged in");
    if (!(z->sftp = libssh2_sftp_init(z->ssh))) {
        set_ssh_err(z, "The server does not offer SFTP");
        xstrlcpy(err, z->err, errlen);
        goto fail;
    }
    FreeVec(h);
    return z;
fail:
    FreeVec(h);
    sftp_close(z);
    return NULL;
}

void sftp_close(ZSftp *z)
{
    if (!z)
        return;
    if (z->ssh && z->lost)
        libssh2_session_set_timeout(z->ssh, 1000);      /* nobody is there to say goodbye to */
    if (z->sftp)
        libssh2_sftp_shutdown(z->sftp);
    if (z->ssh) {
        if (!z->lost)
            libssh2_session_disconnect(z->ssh, "Zorro closed the connection");
        libssh2_session_free(z->ssh);
    }
    net_closesocket(z->sock);
    memset(z->pass, 0, sizeof(z->pass));
    FreeVec(z);
}

/* ------------------------------------------------------------------ */
/* operations                                                          */

/* nobody answers any more: no use to wait for it a second time */
static int close_file(ZSftp *z, LIBSSH2_SFTP_HANDLE *h)
{
    if (z->lost)
        libssh2_session_set_timeout(z->ssh, 1000);
    return libssh2_sftp_close(h);
}

static ULONG attr_size(const LIBSSH2_SFTP_ATTRIBUTES *a)
{
    return !(a->flags & LIBSSH2_SFTP_ATTR_SIZE) ? 0 : a->filesize > 0xFFFFFFFFULL ? 0xFFFFFFFF : (ULONG)a->filesize;
}

LONG sftp_stat(ZSftp *z, const char *path, BOOL *dir, ULONG *size, ULONG *when)
{
    LIBSSH2_SFTP_ATTRIBUTES a;
    char p8[ZPATH_MAX * 2];
    net_to_utf8(path, p8, sizeof(p8));
    if (libssh2_sftp_stat(z->sftp, p8, &a)) {
        set_sftp_err(z, "Cannot read");
        return ERROR_OBJECT_NOT_FOUND;
    }
    *dir = LIBSSH2_SFTP_S_ISDIR(a.permissions);
    *size = attr_size(&a);
    if (when)
        *when = a.flags & LIBSSH2_SFTP_ATTR_ACMODTIME ? a.mtime : 0;
    return 0;
}

LONG sftp_list(ZSftp *z, const char *path, ZListing *l, char *err, ULONG errlen)
{
    LIBSSH2_SFTP_HANDLE *h;
    LIBSSH2_SFTP_ATTRIBUTES a;
    char p8[ZPATH_MAX * 2], name8[512], name[256];
    int n;

    if (!rem_listing_begin(l))
        return l->error;
    net_to_utf8(path, p8, sizeof(p8));
    if (!(h = libssh2_sftp_opendir(z->sftp, p8))) {
        set_sftp_err(z, "Cannot open folder");
        xstrlcpy(err, z->err, errlen);
        return l->error = ERROR_OBJECT_NOT_FOUND;
    }
    while ((n = libssh2_sftp_readdir(h, name8, sizeof(name8), &a)) > 0) {
        BOOL dir = LIBSSH2_SFTP_S_ISDIR(a.permissions);
        ULONG size = attr_size(&a);
        BOOL link = LIBSSH2_SFTP_S_ISLNK(a.permissions);
        LONG t = (a.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) && a.mtime > EPOCH_DIFF ? (LONG)(a.mtime - EPOCH_DIFF) : 0;
        if (!strcmp(name8, ".") || !strcmp(name8, ".."))
            continue;
        if (link) {
            /* show a link as what it points to */
            LIBSSH2_SFTP_ATTRIBUTES ta;
            char full[ZPATH_MAX * 2];
            snprintf(full, sizeof(full), "%s/%s", strcmp(p8, "/") ? p8 : "", name8);
            if (!libssh2_sftp_stat(z->sftp, full, &ta)) {
                dir = LIBSSH2_SFTP_S_ISDIR(ta.permissions);
                size = attr_size(&ta);
            }
        }
        net_from_utf8(name8, name, sizeof(name));
        if (rem_listing_add(l, name, dir, size, t) && link)
            l->ent[l->count - 1]->flags |= ZEF_LINK;
    }
    if (n < 0) {
        /* not a part of a folder as if it were all of it */
        set_sftp_err(z, "Cannot read folder");
        xstrlcpy(err, z->err, errlen);
        l->error = ERROR_OBJECT_NOT_FOUND;
    }
    libssh2_sftp_closedir(h);
    return l->error;
}

/* utc: the file's date, seconds since 1978 (NULL: not wanted) */
LONG sftp_get(ZSftp *z, const char *path, BPTR out, ULONG from, LONG *utc, volatile BOOL *abort, volatile ULONG *bytes)
{
    LIBSSH2_SFTP_HANDLE *h;
    char p8[ZPATH_MAX * 2], *buf;
    ssize_t n = 0;
    LONG err = 0;

    net_to_utf8(path, p8, sizeof(p8));
    if (!(buf = AllocVec(CHUNK, MEMF_ANY)))
        return ERROR_NO_FREE_STORE;
    if (!(h = libssh2_sftp_open(z->sftp, p8, LIBSSH2_FXF_READ, 0))) {
        set_sftp_err(z, "Cannot open");
        FreeVec(buf);
        return ERROR_OBJECT_NOT_FOUND;
    }
    if (from)
        libssh2_sftp_seek64(h, from);
    while (!*abort && (n = libssh2_sftp_read(h, buf, net_chunk(CHUNK))) > 0) {
        if (Write(out, buf, n) != n) {
            err = IoErr();
            break;
        }
        *bytes += n;
        net_pace(n);
    }
    if (!err && n < 0) {                /* (stopped too: then z->lost matters) */
        set_sftp_err(z, "Download failed");
        err = ERROR_READ_PROTECTED;
    }
    if (utc && !err && !*abort) {
        LIBSSH2_SFTP_ATTRIBUTES a;
        if (!libssh2_sftp_fstat(h, &a) && (a.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) && a.mtime > EPOCH_DIFF)
            *utc = (LONG)(a.mtime - EPOCH_DIFF);
    }
    close_file(z, h);
    FreeVec(buf);
    return *abort ? ERROR_BREAK : err;
}

LONG sftp_put(ZSftp *z, const char *path, BPTR in, LONG utc, volatile BOOL *abort, volatile ULONG *bytes)
{
    LIBSSH2_SFTP_HANDLE *h;
    char p8[ZPATH_MAX * 2], *buf;
    LONG n = 0, err = 0;

    net_to_utf8(path, p8, sizeof(p8));
    if (!(buf = AllocVec(CHUNK, MEMF_ANY)))
        return ERROR_NO_FREE_STORE;
    if (!(h = libssh2_sftp_open(z->sftp, p8,
                                LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
                                LIBSSH2_SFTP_S_IRUSR | LIBSSH2_SFTP_S_IWUSR |
                                LIBSSH2_SFTP_S_IRGRP | LIBSSH2_SFTP_S_IROTH))) {
        set_sftp_err(z, "Cannot create");
        FreeVec(buf);
        return ERROR_WRITE_PROTECTED;
    }
    while (!*abort && (n = Read(in, buf, net_chunk(CHUNK))) > 0) {
        char *p = buf;
        while (n > 0) {
            ssize_t w = libssh2_sftp_write(h, p, n);
            if (w <= 0) {
                set_sftp_err(z, "Upload failed");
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
    if (close_file(z, h) && !err && !*abort) {
        set_sftp_err(z, "Upload failed");       /* a full disk can show here only */
        err = ERROR_WRITE_PROTECTED;
    }
    if (utc > 0 && !err && !*abort) {
        /* the date of the original; a server may refuse, that is no error */
        LIBSSH2_SFTP_ATTRIBUTES a;
        memset(&a, 0, sizeof(a));
        a.flags = LIBSSH2_SFTP_ATTR_ACMODTIME;
        a.atime = a.mtime = (ULONG)utc + EPOCH_DIFF;
        libssh2_sftp_setstat(z->sftp, p8, &a);
    }
    FreeVec(buf);
    return *abort ? ERROR_BREAK : err;
}

LONG sftp_op(ZSftp *z, int op, const char *a, const char *b)
{
    char a8[ZPATH_MAX * 2], b8[ZPATH_MAX * 2];
    int rc;
    net_to_utf8(a, a8, sizeof(a8));
    switch (op) {
    case SOP_MKDIR:
        rc = libssh2_sftp_mkdir(z->sftp, a8, LIBSSH2_SFTP_S_IRWXU | LIBSSH2_SFTP_S_IRGRP |
                                LIBSSH2_SFTP_S_IXGRP | LIBSSH2_SFTP_S_IROTH | LIBSSH2_SFTP_S_IXOTH);
        break;
    case SOP_DELETE:
        rc = libssh2_sftp_unlink(z->sftp, a8);
        break;
    case SOP_RMDIR:
        rc = libssh2_sftp_rmdir(z->sftp, a8);
        break;
    case SOP_RENAME:
        net_to_utf8(b, b8, sizeof(b8));
        rc = libssh2_sftp_rename_ex(z->sftp, a8, strlen(a8), b8, strlen(b8),
                                    LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC |
                                    LIBSSH2_SFTP_RENAME_NATIVE);
        break;
    default:
        return ERROR_ACTION_NOT_KNOWN;
    }
    if (rc) {
        set_sftp_err(z, "The server refused");
        return ERROR_WRITE_PROTECTED;
    }
    return 0;
}
