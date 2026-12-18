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
    char  rbuf[1024];
    LONG  rlen, rpos;
} ZFtp;

ZFtp *ftp_connect(const ZUrl *u, char *err, ULONG errlen);
void  ftp_close(ZFtp *f);
int   ftp_cmd(ZFtp *f, const char *fmt, ...);
LONG  ftp_list(ZFtp *f, const char *path, ZListing *l);
/* transfers: progress in *bytes, stop when *abort; 0 = ok, else error text in f->reply */
LONG  ftp_get(ZFtp *f, const char *rpath, BPTR out, volatile BOOL *abort, volatile ULONG *bytes);
LONG  ftp_put(ZFtp *f, const char *rpath, BPTR in, volatile BOOL *abort, volatile ULONG *bytes);
BOOL  ftp_isdir(ZFtp *f, const char *rpath);

const char *net_pass_get(const ZUrl *u);
void  net_pass_put(const ZUrl *u);
void  net_pass_clear(void);
ZFtp *ftp_open_url(ZUrl *u, char *err, ULONG errlen);

#endif
