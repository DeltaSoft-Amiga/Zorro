/* Zorro - networking: per-task bsdsocket base, URLs, FTP client */
#ifndef ZORRO_NET_H
#define ZORRO_NET_H

/* every task that uses sockets has its own bsdsocket.library base */
struct Library *zsock_base(void);
BOOL  zsock_open(void);            /* for the calling task */
void  zsock_close(void);           /* for the calling task */

#define NET_TIMEOUT 20             /* seconds */

/* ftp://user:pass@host:port/path */
typedef struct ZUrl {
    char scheme[8];
    char user[64];
    char pass[64];
    char host[128];
    UWORD port;
    char path[ZPATH_MAX];          /* always starts with '/' */
} ZUrl;

BOOL  url_parse(const char *s, ZUrl *u);
BOOL  url_is_remote(const char *s);
/* "ftp://user@host:port" + path (no password) */
void  url_format(const ZUrl *u, const char *path, char *out, ULONG len);

typedef struct ZFtp {
    LONG  ctrl;
    ULONG peer;                    /* server address (network order) */
    ZUrl  url;
    int   code;                    /* last reply code */
    char  reply[512];              /* last reply line */
    BOOL  mlsd;                    /* server supports MLSD */
    BOOL  utf8, saw8;              /* names in UTF-8 (FEAT says so) */
    char  rbuf[1024];
    LONG  rlen, rpos;
} ZFtp;

ZFtp *ftp_connect(const ZUrl *u, char *err, ULONG errlen);
void  ftp_close(ZFtp *f);
int   ftp_cmd(ZFtp *f, const char *fmt, ...);
LONG  ftp_list(ZFtp *f, const char *path, ZListing *l);
/* transfers: progress in *bytes, stop when *abort; 0 = ok, else error text in f->reply */
LONG  ftp_get(ZFtp *f, const char *rpath, BPTR out, ULONG from, volatile BOOL *abort, volatile ULONG *bytes);
LONG  ftp_put(ZFtp *f, const char *rpath, BPTR in, volatile BOOL *abort, volatile ULONG *bytes);
BOOL  ftp_isdir(ZFtp *f, const char *rpath);

/* ---- protocol-neutral remote access (FTP or SFTP) ---- */
enum { RP_FTP, RP_SFTP, RP_SMB };

typedef struct ZRemote {
    int   proto;
    ZUrl  url;                     /* connected as (with the password) */
    char  error[256];              /* last server error */
    BOOL  lost;                    /* the connection broke */
    struct ZFtp  *ftp;
    struct ZSftp *sftp;
    struct ZSmb  *smb;
} ZRemote;

/* err starts with "Login failed" when the password was refused */
ZRemote *rem_open(ZUrl *u, char *err, ULONG errlen);
void  rem_close(ZRemote *r);
BOOL  rem_reopen(ZRemote *r, char *err, ULONG errlen);   /* after r->lost: a new connection in its place */
/* what tells this state of a file from another one (its size and date); FALSE: not known */
BOOL  rem_stamp(ZRemote *r, const char *path, char *out, ULONG len);
BOOL  rem_same(ZRemote *r, const ZUrl *u);
const char *rem_proto_name(ZRemote *r);
LONG  rem_list(ZRemote *r, const char *path, ZListing *l);
BOOL  rem_isdir(ZRemote *r, const char *path);
BOOL  rem_islink(ZRemote *r, const char *path);
BOOL  rem_mark_links(ZRemote *r, const char *path, ZListing *l);
BOOL  rem_size(ZRemote *r, const char *path, ULONG *size);   /* TRUE if a file */
/* date: the file's own, in seconds since 1978 local time, 0 = not known. get
 * fills it in (NULL: not wanted); put gives it to the new file. Not on FTP. */
/* from: get leaves out so many bytes at the start of the file (they are in out
 * already); ERROR_SEEK_ERROR: this server cannot do that */
LONG  rem_get(ZRemote *r, const char *path, BPTR out, ULONG from, LONG *date, volatile BOOL *abort, volatile ULONG *bytes);
LONG  rem_put(ZRemote *r, const char *path, BPTR in, LONG date, volatile BOOL *abort, volatile ULONG *bytes);
/* file jobs: called with every block that went over the network. It waits as long
 * as the speed limit wants, and while the jobs are paused (fileops.c) */
void  net_pace(ULONG bytes);
BOOL  net_stopping(void);             /* this task is the file job, and the user stopped it */
ULONG net_chunk(ULONG most);        /* a good size for the blocks, no more than most */
LONG  net_local_secs(LONG utc);     /* seconds since 1978, UTC -> local time */
LONG  net_utc_secs(LONG local);     /* and back */
BOOL  rem_mkdir(ZRemote *r, const char *path);
BOOL  rem_delete(ZRemote *r, const char *path);
BOOL  rem_rmdir(ZRemote *r, const char *path);
BOOL  rem_rename(ZRemote *r, const char *from, const char *to);

/* listings built by the protocol modules */
BOOL  rem_listing_begin(ZListing *l);
/* utcsecs: seconds since 1978-01-01 UTC, 0 = unknown */
BOOL  rem_listing_add(ZListing *l, const char *name, BOOL dir, ULONG size, LONG utcsecs);

/* SFTP (sftp.c) */
struct ZSftp *sftp_open(ZUrl *u, char *err, ULONG errlen);
void  sftp_close(struct ZSftp *s);
LONG  sftp_list(struct ZSftp *s, const char *path, ZListing *l, char *err, ULONG errlen);
LONG  sftp_stat(struct ZSftp *s, const char *path, BOOL *dir, ULONG *size, ULONG *when);
LONG  sftp_get(struct ZSftp *s, const char *path, BPTR out, ULONG from, LONG *utc, volatile BOOL *abort, volatile ULONG *bytes);
LONG  sftp_put(struct ZSftp *s, const char *path, BPTR in, LONG utc, volatile BOOL *abort, volatile ULONG *bytes);
LONG  sftp_op(struct ZSftp *s, int op, const char *a, const char *b);  /* 0 = ok */
enum { SOP_MKDIR, SOP_DELETE, SOP_RMDIR, SOP_RENAME };
void  sftp_errtext(struct ZSftp *s, char *buf, ULONG len);
BOOL  sftp_lost(struct ZSftp *s);

/* UTF-8 <-> Latin-1 for remote names (net.c) */
void  net_to_utf8(const char *in, char *out, ULONG len);
void  net_from_utf8(const char *in, char *out, ULONG len);

/* SMB2/3 (smb.c) */
struct ZSmb *smb_open(ZUrl *u, char *err, ULONG errlen);
void  smb_close(struct ZSmb *s);
LONG  smb_list(struct ZSmb *s, const char *path, ZListing *l, char *err, ULONG errlen);
LONG  smb_stat(struct ZSmb *s, const char *path, BOOL *dir, ULONG *size, ULONG *when);
LONG  smb_get(struct ZSmb *s, const char *path, BPTR out, ULONG from, LONG *utc, volatile BOOL *abort, volatile ULONG *bytes);
LONG  smb_put(struct ZSmb *s, const char *path, BPTR in, LONG utc, volatile BOOL *abort, volatile ULONG *bytes);
LONG  smb_op(struct ZSmb *s, int op, const char *a, const char *b);  /* 0 = ok */
void  smb_errtext(struct ZSmb *s, char *buf, ULONG len);
BOOL  smb_lost(struct ZSmb *s);

LONG  net_connect(const char *host, UWORD port, char *err, ULONG errlen);
void  net_closesocket(LONG s);
void  net_nonblock(LONG s, BOOL on);

/* AmiSSL per task (zssl.c) */
BOOL  zssl_open(char *err, ULONG errlen);
void  zssl_close(void);

/* Zorro.sftp and Zorro.smb (netmod.c) */
void  netmod_setup(void);
void  netmod_cleanup(void);

/* host key confirmation (gui.c); TRUE = trust and remember */
BOOL  gui_confirm_hostkey(const char *host, const char *keytype, const char *fingerprint, BOOL changed);

/* names and passwords kept on the disk, encrypted (keep.c); only the main task */
BOOL  keep_get(ZUrl *u, BOOL anyuser);
BOOL  keep_put(const ZUrl *u, BOOL put);
LONG  keep_list(char *out, ULONG len);
void  keep_stir(void);
/* the window that asks for them (login.c); *keep: the tick */
BOOL  login_ask(ZUrl *u, BOOL *keep);
void  login_kept(ZUrl *here);       /* what is kept, and forgetting it; here: this server, or NULL */

const char *net_pass_get(const ZUrl *u);
void  net_pass_put(const ZUrl *u);
void  net_pass_clear(void);
ZFtp *ftp_open_url(ZUrl *u, char *err, ULONG errlen);

#endif
