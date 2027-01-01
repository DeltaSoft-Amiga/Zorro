/*
 * Zorro - networking with any bsdsocket.library stack (Roadshow, AmiTCP,
 * Miami...), and a small FTP client.
 *
 * bsdsocket.library bases belong to the task that opened them, so the
 * main task and the worker each get their own (zsock_base()).
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/var.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <proto/locale.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>

#include "zorro.h"
#include "net.h"

#define BSDSOCKET_BASE_NAME zsock_base()
#include <proto/bsdsocket.h>
#include <sys/ioctl.h>
#include <sys/filio.h>

/* ------------------------------------------------------------------ */
/* per-task socket bases                                               */

#define MAXTASKS 4
static struct { struct Task *task; struct Library *base; } socks[MAXTASKS];

struct Library *zsock_base(void)
{
    struct Task *me = FindTask(NULL);
    int i;
    for (i = 0; i < MAXTASKS; i++)
        if (socks[i].task == me)
            return socks[i].base;
    return NULL;
}

BOOL zsock_open(void)
{
    struct Task *me = FindTask(NULL);
    int i, freei = -1;
    BOOL mine = FALSE;
    /* the slot is taken before OpenLibrary(): that waits, and another task
     * could find the same slot free */
    Forbid();
    for (i = 0; i < MAXTASKS && !mine; i++) {
        if (socks[i].task == me)
            mine = TRUE;
        else if (!socks[i].task && freei < 0)
            freei = i;
    }
    if (!mine && freei >= 0)
        socks[freei].task = me;
    Permit();
    if (mine)
        return TRUE;
    if (freei < 0)
        return FALSE;
    if (!(socks[freei].base = OpenLibrary((STRPTR)"bsdsocket.library", 4))) {
        socks[freei].task = NULL;
        return FALSE;
    }
    return TRUE;
}

void zsock_close(void)
{
    struct Task *me = FindTask(NULL);
    int i;
    for (i = 0; i < MAXTASKS; i++)
        if (socks[i].task == me) {
            CloseLibrary(socks[i].base);
            socks[i].base = NULL;
            socks[i].task = NULL;       /* last: now another task may have it */
        }
}

/* ------------------------------------------------------------------ */
/* URLs                                                                */

BOOL url_is_remote(const char *s)
{
    return !Strnicmp((STRPTR)s, (STRPTR)"ftp://", 6) || !Strnicmp((STRPTR)s, (STRPTR)"sftp://", 7) ||
           !Strnicmp((STRPTR)s, (STRPTR)"smb://", 6);
}

/* ------------------------------------------------------------------ */
/* character sets: servers speak UTF-8, the Amiga Latin-1. A name with
 * characters Latin-1 has no room for (Greek, Cyrillic, ...) stays in raw
 * UTF-8 bytes: it looks odd, but it can still be opened, copied and
 * renamed, where a '?' in its place would match nothing on the server. */

/* TRUE if s is valid UTF-8 with at least one character above 0xFF */
static BOOL wide_utf8(const UBYTE *s)
{
    BOOL wide = FALSE;
    while (*s) {
        ULONG c, k;
        if (*s < 0x80) { s++; continue; }
        if ((*s & 0xE0) == 0xC0) { c = *s & 0x1F; k = 1; }
        else if ((*s & 0xF0) == 0xE0) { c = *s & 0x0F; k = 2; }
        else if ((*s & 0xF8) == 0xF0) { c = *s & 0x07; k = 3; }
        else return FALSE;
        for (s++; k; k--, s++) {
            if ((*s & 0xC0) != 0x80)
                return FALSE;
            c = (c << 6) | (*s & 0x3F);
        }
        if (c > 0xFF)
            wide = TRUE;
    }
    return wide;
}

void net_to_utf8(const char *in, char *out, ULONG len)
{
    const UBYTE *s = (const UBYTE *)in;
    ULONG n = 0;
    if (wide_utf8(s)) {
        xstrlcpy(out, in, len);
        return;
    }
    for (; *s && n + 2 < len; s++) {
        if (*s < 0x80)
            out[n++] = *s;
        else {
            out[n++] = 0xC0 | (*s >> 6);
            out[n++] = 0x80 | (*s & 0x3F);
        }
    }
    out[n] = 0;
}

void net_from_utf8(const char *in, char *out, ULONG len)
{
    const UBYTE *s = (const UBYTE *)in;
    ULONG n = 0;
    if (wide_utf8(s)) {
        xstrlcpy(out, in, len);
        return;
    }
    while (*s && n + 1 < len) {
        if (*s < 0x80)
            out[n++] = *s++;
        else if ((*s & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
            out[n++] = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
            s += 2;
        } else {
            out[n++] = '?';     /* not UTF-8 at all */
            s++;
            while ((*s & 0xC0) == 0x80) s++;
        }
    }
    out[n] = 0;
}

static UWORD url_default_port(const char *scheme)
{
    if (!Stricmp((STRPTR)scheme, (STRPTR)"sftp"))
        return 22;
    if (!Stricmp((STRPTR)scheme, (STRPTR)"smb"))
        return 445;
    return 21;
}

BOOL url_parse(const char *s, ZUrl *u)
{
    const char *p, *at, *slash, *colon;
    memset(u, 0, sizeof(*u));
    if (!(p = strstr(s, "://")))
        return FALSE;
    if (p - s >= (LONG)sizeof(u->scheme))
        return FALSE;
    memcpy(u->scheme, s, p - s);
    u->scheme[p - s] = 0;
    p += 3;
    slash = strchr(p, '/');
    if (!slash)
        slash = p + strlen(p);
    /* user[:pass]@ (the last '@' before the path) */
    at = NULL;
    {
        const char *q;
        for (q = p; q < slash; q++)
            if (*q == '@') at = q;
    }
    if (at) {
        const char *c = memchr(p, ':', at - p);
        LONG ul = (c ? c : at) - p;
        if (ul >= (LONG)sizeof(u->user)) ul = sizeof(u->user) - 1;
        memcpy(u->user, p, ul);
        if (c) {
            LONG pl = at - c - 1;
            if (pl >= (LONG)sizeof(u->pass)) pl = sizeof(u->pass) - 1;
            memcpy(u->pass, c + 1, pl);
        }
        p = at + 1;
    }
    colon = memchr(p, ':', slash - p);
    {
        LONG hl = (colon ? colon : slash) - p;
        if (hl <= 0 || hl >= (LONG)sizeof(u->host))
            return FALSE;
        memcpy(u->host, p, hl);
    }
    u->port = colon ? atoi(colon + 1) : url_default_port(u->scheme);
    if (*slash)
        xstrlcpy(u->path, slash, sizeof(u->path));
    else
        strcpy(u->path, "/");
    /* no trailing slash except for the root */
    {
        LONG n = strlen(u->path);
        while (n > 1 && u->path[n - 1] == '/')
            u->path[--n] = 0;
    }
    if (!u->user[0])
        strcpy(u->user, "anonymous");
    return TRUE;
}

void url_format(const ZUrl *u, const char *path, char *out, ULONG len)
{
    BOOL defport = u->port == url_default_port(u->scheme);
    char port[8] = "";
    if (!defport)
        snprintf(port, sizeof(port), ":%u", (unsigned)u->port);
    if (!strcmp(u->user, "anonymous"))
        snprintf(out, len, "%s://%s%s%s", u->scheme, u->host, port, path);
    else
        snprintf(out, len, "%s://%s@%s%s%s", u->scheme, u->user, u->host, port, path);
}

/* ------------------------------------------------------------------ */
/* sockets with timeouts                                               */

static BOOL wait_sock(LONG s, BOOL forwrite, int secs)
{
    fd_set fds;
    struct timeval tv;
    ULONG sig = SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_E;    /* (E: the file job is stopped) */
    FD_ZERO(&fds);
    FD_SET(s, &fds);
    if (net_stopping() && secs > 2) {
        secs = 2;                       /* the user does not want to wait */
        sig = SIGBREAKF_CTRL_C;
    }
    tv.tv_secs = secs;
    tv.tv_micro = 0;
    return WaitSelect(s + 1, forwrite ? NULL : &fds, forwrite ? &fds : NULL, NULL, &tv, &sig) > 0;
}

static LONG tcp_connect(ULONG addr, UWORD port, char *err, ULONG errlen)
{
    struct sockaddr_in sa;
    LONG s, one = 1, zero = 0, e;

    if ((s = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        snprintf(err, errlen, "Cannot create a socket");
        return -1;
    }
    memset(&sa, 0, sizeof(sa));
    sa.sin_len = sizeof(sa);
    sa.sin_family = AF_INET;
    sa.sin_port = port;                 /* m68k is big endian: htons() is a no-op */
    sa.sin_addr.s_addr = addr;
    IoctlSocket(s, FIONBIO, (char *)&one);
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) < 0 && (e = Errno()) != EINPROGRESS) {
        snprintf(err, errlen, e == ECONNREFUSED ? "Connection refused" : "Connection failed (error %d)", (int)e);
        CloseSocket(s);
        return -1;
    }
    if (!wait_sock(s, TRUE, NET_TIMEOUT)) {
        snprintf(err, errlen, "Connection timed out");
        CloseSocket(s);
        return -1;
    }
    {
        LONG el = sizeof(e);
        e = 0;
        getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &el);
        if (e) {
            snprintf(err, errlen, "Connection failed (error %d)", (int)e);
            CloseSocket(s);
            return -1;
        }
    }
    IoctlSocket(s, FIONBIO, (char *)&zero);
    return s;
}

static ULONG resolve(const char *host)
{
    struct hostent *h;
    ULONG a = inet_addr((STRPTR)host);
    if (a != INADDR_NONE)
        return a;
    if ((h = gethostbyname((STRPTR)host)) && h->h_addr_list[0])
        return *(ULONG *)h->h_addr_list[0];
    return INADDR_NONE;
}

/* -1: the connection broke; -2: nothing moves any more */
static LONG send_all(LONG s, const void *buf, LONG len)
{
    const char *p = buf;
    while (len > 0) {
        LONG n;
        if (!wait_sock(s, TRUE, NET_TIMEOUT))
            return -2;
        if ((n = send(s, (APTR)p, len, 0)) <= 0)
            return -1;
        p += n;
        len -= n;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* FTP control connection                                              */

static int read_line(ZFtp *f, char *line, int max)
{
    int n = 0;
    for (;;) {
        if (f->rpos >= f->rlen) {
            if (!wait_sock(f->ctrl, FALSE, NET_TIMEOUT))
                return -1;
            f->rlen = recv(f->ctrl, f->rbuf, sizeof(f->rbuf), 0);
            f->rpos = 0;
            if (f->rlen <= 0)
                return -1;
        }
        {
            char c = f->rbuf[f->rpos++];
            if (c == '\n') {
                if (n && line[n - 1] == '\r') n--;
                line[n] = 0;
                return n;
            }
            if (n < max - 1)
                line[n++] = c;
        }
    }
}

/* read a (possibly multi-line) reply; returns the code */
static int get_reply(ZFtp *f)
{
    char line[512];
    int code;
    if (read_line(f, line, sizeof(line)) < 0) {
        strcpy(f->reply, "Connection lost");
        return f->code = 0;
    }
    code = atoi(line);
    if (strlen(line) > 3 && line[3] == '-') {
        char end[5];
        snprintf(end, sizeof(end), "%.3s ", line);
        do {
            if (read_line(f, line, sizeof(line)) < 0) {
                strcpy(f->reply, "Connection lost");
                return f->code = 0;
            }
            if (strstr(line, "UTF8"))
                f->saw8 = TRUE;
        } while (strncmp(line, end, 4));
    }
    xstrlcpy(f->reply, line, sizeof(f->reply));
    return f->code = code;
}

int ftp_cmd(ZFtp *f, const char *fmt, ...)
{
    char buf[ZPATH_MAX * 2 + 16];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
    va_end(ap);
    if (f->utf8) {
        char raw[ZPATH_MAX + 16];
        xstrlcpy(raw, buf, sizeof(raw));
        net_to_utf8(raw, buf, sizeof(buf) - 2);
        n = strlen(buf);
    }
    if (n > (int)sizeof(buf) - 3) n = sizeof(buf) - 3;
    buf[n++] = '\r';
    buf[n++] = '\n';
    DBG("ftp> %.*s", n - 2, buf);
    if (send_all(f->ctrl, buf, n) < 0) {
        strcpy(f->reply, "Connection lost");
        return f->code = 0;
    }
    get_reply(f);
    DBG("ftp< %s", f->reply);
    return f->code;
}

ZFtp *ftp_connect(const ZUrl *u, char *err, ULONG errlen)
{
    ZFtp *f;
    ULONG addr;
    int c;

    if (!zsock_open()) {
        snprintf(err, errlen, "No TCP/IP stack is running (bsdsocket.library)");
        return NULL;
    }
    if (!(f = AllocVec(sizeof(ZFtp), MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    f->url = *u;
    f->ctrl = -1;
    if ((addr = resolve(u->host)) == INADDR_NONE) {
        snprintf(err, errlen, "Unknown host \"%s\"", u->host);
        goto fail;
    }
    f->peer = addr;
    if ((f->ctrl = tcp_connect(addr, u->port, err, errlen)) < 0)
        goto fail;
    if (get_reply(f) != 220) {
        snprintf(err, errlen, "%s", f->reply);
        goto fail;
    }
    c = ftp_cmd(f, "USER %s", u->user);
    if (c == 331)
        c = ftp_cmd(f, "PASS %s", u->pass[0] ? u->pass : (!strcmp(u->user, "anonymous") ? "zorro@amiga" : ""));
    if (c != 230) {
        snprintf(err, errlen, "Login failed: %s", f->reply);
        goto fail;
    }
    ftp_cmd(f, "TYPE I");
    /* does the server speak MLSD (exact sizes and dates)? */
    f->saw8 = FALSE;
    if (ftp_cmd(f, "FEAT") == 211) {
        f->utf8 = f->saw8;
        /* get_reply() keeps only the last line; ask again cheaply */
        f->mlsd = TRUE;
    }
    return f;
fail:
    if (f->ctrl >= 0)
        CloseSocket(f->ctrl);
    FreeVec(f);
    return NULL;
}

void ftp_close(ZFtp *f)
{
    if (!f)
        return;
    if (f->ctrl >= 0) {
        if (f->code)                    /* else it is broken, and would only be waited for */
            ftp_cmd(f, "QUIT");
        CloseSocket(f->ctrl);
    }
    FreeVec(f);
}

/* open a passive data connection */
static LONG data_conn(ZFtp *f)
{
    char err[64], *p;
    UWORD port = 0;
    if (ftp_cmd(f, "EPSV") == 229 && (p = strstr(f->reply, "(|||"))) {
        port = atoi(p + 4);
    } else if (f->code && ftp_cmd(f, "PASV") == 227 && (p = strchr(f->reply, '('))) {
        int h[6];
        if (sscanf(p + 1, "%d,%d,%d,%d,%d,%d", &h[0], &h[1], &h[2], &h[3], &h[4], &h[5]) == 6)
            port = (h[4] << 8) | h[5];
    }
    if (!port)
        return -1;
    /* always the server's address: works behind NAT */
    return tcp_connect(f->peer, port, err, sizeof(err));
}

/* ------------------------------------------------------------------ */
/* listings                                                            */

static const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";

/* seconds to add to UTC for local time (from Locale prefs); read again every
 * few seconds, so a change in Prefs/Locale needs no restart */
static LONG utc_shift(void)
{
    static LONG shift, when = -1;
    struct DateStamp ds;
    LONG now, s = 0;        /* set in one step at the end: the worker reads it too */
    DateStamp(&ds);
    now = ds.ds_Days * 86400 + ds.ds_Minute * 60 + ds.ds_Tick / 50;
    if (when < 0 || now < when || now - when > 5) {
        char v[16];
        /* ENV:Zorro/UTCOffset (minutes east of UTC, e.g. 120) wins over
         * Locale prefs, whose time zone is often left unset */
        if (GetVar((STRPTR)"Zorro/UTCOffset", (STRPTR)v, sizeof(v), GVF_GLOBAL_ONLY) > 0)
            s = atol(v) * 60;
        else {
            /* until Prefs/Locale was saved once, locale.library says 5
             * hours east of GMT (and USA): then the zone is not known */
            BPTR l = Lock((STRPTR)"ENV:Sys/locale.prefs", SHARED_LOCK);
            struct Locale *loc = l ? OpenLocale(NULL) : NULL;
            if (l)
                UnLock(l);
            if (loc) {
                s = -loc->loc_GMTOffset * 60;   /* minutes west of GMT */
                DBG("locale GMT offset %d min", (int)loc->loc_GMTOffset);
                CloseLocale(loc);
            }
        }
        shift = s;
        when = now;
    }
    return shift;
}

static void set_date_utc(ZEntry *e, int y, int mo, int d, int h, int mi);

LONG net_local_secs(LONG utc)
{
    LONG s = utc + utc_shift();
    return utc <= 0 || s < 0 ? 0 : s;
}

LONG net_utc_secs(LONG local)
{
    LONG s = local - utc_shift();
    return local <= 0 || s < 0 ? 0 : s;
}

static void set_date(ZEntry *e, int y, int mo, int d, int h, int mi)
{
    struct ClockData cd;
    memset(&cd, 0, sizeof(cd));
    cd.year = y; cd.month = mo; cd.mday = d; cd.hour = h; cd.min = mi;
    if (y >= 1978 && mo >= 1 && mo <= 12 && d >= 1 && d <= 31) {
        ULONG secs = Date2Amiga(&cd);
        e->date.ds_Days = secs / 86400;
        e->date.ds_Minute = (secs % 86400) / 60;
        e->date.ds_Tick = 0;
    }
}

ZEntry *lst_new_entry(ZListing *l, const char *name, BOOL dir)
{
    /* (a name with a slash is none: no server should send it) */
    if (!name[0] || !strcmp(name, ".") || !strcmp(name, "..") || strchr(name, '/'))
        return NULL;
    return lst_new_found(l, name, dir);
}

/* the same for search results: their names are paths below the folder searched */
ZEntry *lst_new_found(ZListing *l, const char *name, BOOL dir)
{
    ZEntry *e;
    /* (l->error: a listing that is not complete must not pass for one) */
    if (!l->pool || !(e = AllocPooled(l->pool, sizeof(ZEntry)))) {
        l->error = ERROR_NO_FREE_STORE;
        return NULL;
    }
    memset(e, 0, sizeof(*e));
    if (!(e->name = pool_strdup(l->pool, name))) {
        l->error = ERROR_NO_FREE_STORE;
        return NULL;
    }
    e->dtype = dir ? ST_USERDIR : ST_FILE;
    return e;
}

BOOL lst_finish_entry(ZListing *l, ZEntry *e)
{
    char tmp[32];
    if (!e || !e->name)
        return FALSE;
    e->kind = kind_from_name(e->name, e->dtype, e->prot);
    if (e->dtype > 0) {
        e->sizetxt = (STRPTR)"";
        l->ndirs++;
    } else {
        fmt_size(tmp, sizeof(tmp), e->size);
        e->sizetxt = pool_strdup(l->pool, tmp);
        l->nfiles++;
        if (l->totalsize + e->size >= l->totalsize)
            l->totalsize += e->size;
    }
    if (e->date.ds_Days) {
        fmt_date(tmp, sizeof(tmp), &e->date);
        e->datetxt = pool_strdup(l->pool, tmp);
    } else
        e->datetxt = (STRPTR)"";
    if (!e->sizetxt || !e->datetxt) {
        l->error = ERROR_NO_FREE_STORE;
        return FALSE;
    }
    if (l->count == l->cap) {
        ULONG ncap = l->cap ? l->cap * 2 : 128;
        ZEntry **n = AllocPooled(l->pool, ncap * sizeof(ZEntry *));
        if (!n) {
            l->error = ERROR_NO_FREE_STORE;
            return FALSE;
        }
        if (l->ent) CopyMemQuick(l->ent, n, l->count * sizeof(ZEntry *));
        l->ent = n;
        l->cap = ncap;
    }
    l->ent[l->count++] = e;
    return TRUE;
}

/* "type=dir;size=123;modify=20261218204244; name" */
static void parse_mlsd(ZListing *l, char *line)
{
    char *name = strstr(line, "; ");
    char *f;
    ZEntry *e;
    BOOL dir = FALSE, link = FALSE;
    ULONG size = 0;
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    if (!name)
        return;
    *name = 0;
    name += 2;
    for (f = line; f && *f; ) {
        char *next = strchr(f, ';');
        if (next) *next++ = 0;
        if (!Strnicmp((STRPTR)f, (STRPTR)"type=", 5)) {
            if (!Stricmp((STRPTR)f + 5, (STRPTR)"cdir") || !Stricmp((STRPTR)f + 5, (STRPTR)"pdir"))
                return;
            dir = !Stricmp((STRPTR)f + 5, (STRPTR)"dir");
            link = !dir && Stricmp((STRPTR)f + 5, (STRPTR)"file");      /* OS.unix=slink:... */
        } else if (!Strnicmp((STRPTR)f, (STRPTR)"size=", 5))
            size = strtoul(f + 5, NULL, 10);
        else if (!Strnicmp((STRPTR)f, (STRPTR)"modify=", 7))
            sscanf(f + 7, "%4d%2d%2d%2d%2d", &y, &mo, &d, &h, &mi);
        f = next;
    }
    if ((e = lst_new_entry(l, name, dir))) {
        e->size = dir ? 0 : size;
        if (link)
            e->flags |= ZEF_LINK;
        set_date_utc(e, y, mo, d, h, mi);
        lst_finish_entry(l, e);
    }
}

static void set_date_utc(ZEntry *e, int y, int mo, int d, int h, int mi)
{
    LONG secs;
    set_date(e, y, mo, d, h, mi);
    if (!e->date.ds_Days)
        return;
    secs = e->date.ds_Days * 86400 + e->date.ds_Minute * 60 + utc_shift();
    if (secs < 0) secs = 0;
    e->date.ds_Days = secs / 86400;
    e->date.ds_Minute = (secs % 86400) / 60;
}

/* unix "drwxr-xr-x 2 u g 4096 Dec 18 20:42 name" or DOS "12-18-26 08:42PM <DIR> name" */
static void parse_list(ZListing *l, char *line)
{
    char perm[16], mon[8], tm[8];
    int links, day, n = 0;
    char user[64], group[64];
    ULONG size;
    ZEntry *e;

    if (sscanf(line, "%15s %d %63s %63s %u %7s %d %7s %n", perm, &links, user, group,
               (unsigned *)&size, mon, &day, tm, &n) == 8 && n > 0) {
        char *name = line + n, *m;
        BOOL dir = perm[0] == 'd', link = perm[0] == 'l';
        struct DateStamp now;
        int y, h = 0, mi = 0, mo;
        if (link && (m = strstr(name, " -> ")))
            *m = 0;                     /* show links by their name */
        m = strstr(months, mon);
        mo = m ? (m - months) / 3 + 1 : 0;
        DateStamp(&now);
        if (strchr(tm, ':')) {
            struct ClockData cd;
            Amiga2Date(now.ds_Days * 86400, &cd);
            y = cd.year;
            if (mo > cd.month) y--;     /* "Dec 18 20:42" seen in January */
            sscanf(tm, "%d:%d", &h, &mi);
        } else
            y = atoi(tm);
        if ((e = lst_new_entry(l, name, dir))) {
            e->size = dir ? 0 : size;
            if (link)
                e->flags |= ZEF_LINK;
            set_date(e, y, mo, day, h, mi);
            lst_finish_entry(l, e);
        }
        return;
    }
    {
        int mo, d, y, h, mi;
        char ap[3], what[32];
        if (sscanf(line, "%d-%d-%d %d:%d%2s %31s %n", &mo, &d, &y, &h, &mi, ap, what, &n) == 7 && n > 0) {
            BOOL dir = !strcmp(what, "<DIR>");
            if ((ap[0] == 'P' || ap[0] == 'p') && h < 12) h += 12;
            if ((ap[0] == 'A' || ap[0] == 'a') && h == 12) h = 0;
            if (y < 100) y += y < 70 ? 2000 : 1900;
            if ((e = lst_new_entry(l, line + n, dir))) {
                e->size = dir ? 0 : strtoul(what, NULL, 10);
                set_date(e, y, mo, d, h, mi);
                lst_finish_entry(l, e);
            }
        }
    }
}

/* a line of a listing from the server's UTF-8; if it is not UTF-8 the
 * server does not do what it says, and the names stay as they are */
static void line_from_utf8(ZFtp *f, char *line, ULONG len)
{
    char tmp[600];
    const char *s;
    LONG q = 0;
    net_from_utf8(line, tmp, sizeof(tmp));
    for (s = tmp; *s; s++)
        q += *s == '?';
    for (s = line; *s; s++)
        q -= *s == '?';
    if (q > 0)
        f->utf8 = FALSE;
    else
        xstrlcpy(line, tmp, len);
}

LONG ftp_list(ZFtp *f, const char *path, ZListing *l)
{
    LONG ds;
    char *buf, line[600];
    LONG blen = 0, bcap = 8192, n;
    BOOL mlsd = f->mlsd, cut = FALSE, plain = FALSE;
    int c;

    listing_free(l);
    if (!(l->pool = CreatePool(MEMF_ANY, 16384, 4096)))
        return l->error = ERROR_NO_FREE_STORE;
    if (!(buf = AllocVec(bcap, MEMF_ANY)))
        return l->error = ERROR_NO_FREE_STORE;
again:
    if ((ds = data_conn(f)) < 0) {
        FreeVec(buf);
        return l->error = ERROR_OBJECT_NOT_FOUND;
    }
    c = ftp_cmd(f, mlsd ? "MLSD %s" : plain ? "LIST %s" : "LIST -a %s", path);
    if (c != 150 && c != 125) {
        CloseSocket(ds);
        if (mlsd && c >= 500 && c != 550) {
            mlsd = f->mlsd = FALSE;     /* no MLSD: plain LIST */
            goto again;
        }
        if (!mlsd && !plain && c >= 500) {
            plain = TRUE;               /* "-a" was taken for a name */
            goto again;
        }
        FreeVec(buf);
        return l->error = ERROR_OBJECT_NOT_FOUND;
    }
    /* read everything, then parse line by line */
    for (;;) {
        if (blen == bcap) {
            char *nb = AllocVec(bcap * 2, MEMF_ANY);
            if (!nb) { cut = TRUE; break; }
            CopyMem(buf, nb, blen);
            FreeVec(buf);
            buf = nb;
            bcap *= 2;
        }
        if (!wait_sock(ds, FALSE, NET_TIMEOUT)) { cut = TRUE; break; }
        if ((n = recv(ds, buf + blen, bcap - blen, 0)) <= 0) {
            cut = n < 0;
            break;
        }
        blen += n;
    }
    CloseSocket(ds);
    if (get_reply(f) / 100 != 2 || cut) {
        /* part of a folder is worse than none: a sync or a move would
         * take what is missing for deleted */
        FreeVec(buf);
        return l->error = ERROR_OBJECT_NOT_FOUND;
    }
    if (!blen && !mlsd && !plain) {
        plain = TRUE;                   /* the same, without an error */
        goto again;
    }
    {
        LONG i = 0;
        while (i < blen) {
            LONG k = 0;
            while (i < blen && buf[i] != '\n') {
                if (buf[i] != '\r' && k < (LONG)sizeof(line) - 1)
                    line[k++] = buf[i];
                i++;
            }
            i++;
            line[k] = 0;
            if (k) {
                if (f->utf8) line_from_utf8(f, line, sizeof(line));
                if (mlsd) parse_mlsd(l, line);
                else parse_list(l, line);
            }
        }
    }
    FreeVec(buf);
    return l->error;
}

BOOL ftp_isdir(ZFtp *f, const char *rpath)
{
    char old[ZPATH_MAX] = "/", *q;
    BOOL d;
    if (ftp_cmd(f, "PWD") == 257 && (q = strchr(f->reply, '"'))) {
        char *e = strchr(q + 1, '"');
        if (e) {
            *e = 0;
            if (f->utf8)
                net_from_utf8(q + 1, old, sizeof(old));     /* ftp_cmd() turns it back */
            else
                xstrlcpy(old, q + 1, sizeof(old));
        }
    }
    d = ftp_cmd(f, "CWD %s", rpath) == 250;
    if (d)
        ftp_cmd(f, "CWD %s", old);
    return d;
}

static LONG transfer(ZFtp *f, const char *cmd, const char *rpath, BPTR fh, BOOL upload, ULONG from,
                     volatile BOOL *abort, volatile ULONG *bytes)
{
    LONG ds, n = 0, err = 0;            /* n: stopped before the first block */
    BOOL still = FALSE;                 /* the server is silent: no use to wait for its reply too */
    char *buf;
    int c;

    if (!(buf = AllocVec(32768, MEMF_ANY)))
        return ERROR_NO_FREE_STORE;
    if ((ds = data_conn(f)) < 0) {
        FreeVec(buf);
        return ERROR_OBJECT_NOT_FOUND;
    }
    if (from && ftp_cmd(f, "REST %lu", (unsigned long)from) != 350) {
        CloseSocket(ds);
        FreeVec(buf);
        return f->code ? ERROR_SEEK_ERROR : ERROR_OBJECT_NOT_FOUND;
    }
    c = ftp_cmd(f, "%s %s", cmd, rpath);
    if (c != 150 && c != 125) {
        CloseSocket(ds);
        FreeVec(buf);
        return c == 550 ? ERROR_OBJECT_NOT_FOUND : ERROR_WRITE_PROTECTED;
    }
    if (upload) {
        while (!*abort && (n = Read(fh, buf, net_chunk(32768))) > 0) {
            LONG r = send_all(ds, buf, n);
            if (r < 0) { err = ERROR_WRITE_PROTECTED; still = r == -2; break; }
            *bytes += n;
            net_pace(n);
        }
        if (n < 0) err = IoErr();
    } else {
        for (;;) {
            if (*abort) break;
            if (!wait_sock(ds, FALSE, NET_TIMEOUT)) { err = ERROR_NOT_A_DOS_DISK; still = TRUE; break; }
            if ((n = recv(ds, buf, net_chunk(32768), 0)) <= 0) {
                if (n < 0) err = ERROR_NOT_A_DOS_DISK;
                break;
            }
            if (Write(fh, buf, n) != n) { err = IoErr(); break; }
            *bytes += n;
            net_pace(n);
        }
    }
    CloseSocket(ds);
    FreeVec(buf);
    if (*abort) {
        ftp_cmd(f, "ABOR");
        f->code = 0;                    /* one or two replies more: not to be used again */
        return ERROR_BREAK;
    }
    if (still) {
        strcpy(f->reply, "Connection lost");
        f->code = 0;
        return err;
    }
    if (get_reply(f) != 226 && f->code != 250 && !err)
        err = ERROR_WRITE_PROTECTED;
    return err;
}

LONG ftp_get(ZFtp *f, const char *rpath, BPTR out, ULONG from, volatile BOOL *abort, volatile ULONG *bytes)
{
    return transfer(f, "RETR", rpath, out, FALSE, from, abort, bytes);
}

LONG ftp_put(ZFtp *f, const char *rpath, BPTR in, volatile BOOL *abort, volatile ULONG *bytes)
{
    return transfer(f, "STOR", rpath, in, TRUE, 0, abort, bytes);
}

/* ------------------------------------------------------------------ */
/* passwords given during this session (keep.c has those on the disk)   */

#define NPASS 8
static struct { char host[128]; char user[64]; char pass[64]; } pcache[NPASS];

const char *net_pass_get(const ZUrl *u)
{
    int i;
    for (i = 0; i < NPASS; i++)
        if (pcache[i].host[0] && !Stricmp((STRPTR)pcache[i].host, (STRPTR)u->host) &&
            !strcmp(pcache[i].user, u->user))
            return pcache[i].pass;
    return NULL;
}

void net_pass_put(const ZUrl *u)
{
    static int next;
    int i;
    for (i = 0; i < NPASS; i++)
        if (!Stricmp((STRPTR)pcache[i].host, (STRPTR)u->host) && !strcmp(pcache[i].user, u->user))
            break;
    if (i == NPASS)
        i = next++ % NPASS;
    xstrlcpy(pcache[i].host, u->host, sizeof(pcache[i].host));
    xstrlcpy(pcache[i].user, u->user, sizeof(pcache[i].user));
    xstrlcpy(pcache[i].pass, u->pass, sizeof(pcache[i].pass));
}

void net_pass_clear(void)
{
    memset(pcache, 0, sizeof(pcache));
}

/* connect using the session password cache; FALSE + err if it fails */
ZFtp *ftp_open_url(ZUrl *u, char *err, ULONG errlen)
{
    const char *pw;
    if (!u->pass[0] && (pw = net_pass_get(u)))
        xstrlcpy(u->pass, pw, sizeof(u->pass));
    return ftp_connect(u, err, errlen);
}

/* ------------------------------------------------------------------ */
/* protocol-neutral access                                             */

BOOL rem_listing_begin(ZListing *l)
{
    listing_free(l);
    if (!(l->pool = CreatePool(MEMF_ANY, 16384, 4096))) {
        l->error = ERROR_NO_FREE_STORE;
        return FALSE;
    }
    return TRUE;
}

BOOL rem_listing_add(ZListing *l, const char *name, BOOL dir, ULONG size, LONG utcsecs)
{
    ZEntry *e = lst_new_entry(l, name, dir);
    if (!e)
        return FALSE;
    e->size = dir ? 0 : size;
    if (utcsecs > 0) {
        LONG s = net_local_secs(utcsecs);
        e->date.ds_Days = s / 86400;
        e->date.ds_Minute = (s % 86400) / 60;
        e->date.ds_Tick = (s % 60) * TICKS_PER_SECOND;
    }
    return lst_finish_entry(l, e);
}

static BOOL is_sftp(const ZUrl *u)
{
    return !Stricmp((STRPTR)u->scheme, (STRPTR)"sftp");
}

ZRemote *rem_open(ZUrl *u, char *err, ULONG errlen)
{
    ZRemote *r;
    const char *pw;
    if (!u->pass[0] && (pw = net_pass_get(u)))
        xstrlcpy(u->pass, pw, sizeof(u->pass));
    if (!(r = AllocVec(sizeof(ZRemote), MEMF_ANY | MEMF_CLEAR))) {
        snprintf(err, errlen, "Not enough memory");
        return NULL;
    }
    r->url = *u;
    if (is_sftp(u)) {
        r->proto = RP_SFTP;
        r->sftp = sftp_open(u, err, errlen);
    } else if (!Stricmp((STRPTR)u->scheme, (STRPTR)"smb")) {
        r->proto = RP_SMB;
        r->smb = smb_open(u, err, errlen);
    } else {
        r->proto = RP_FTP;
        r->ftp = ftp_connect(u, err, errlen);
    }
    if (!r->ftp && !r->sftp && !r->smb) {
        FreeVec(r);
        return NULL;
    }
    return r;
}

void rem_close(ZRemote *r)
{
    if (!r)
        return;
    if (r->ftp) ftp_close(r->ftp);
    if (r->sftp) sftp_close(r->sftp);
    if (r->smb) smb_close(r->smb);
    FreeVec(r);
}

BOOL rem_reopen(ZRemote *r, char *err, ULONG errlen)
{
    ZUrl u = r->url;
    ZRemote *n;
    if (r->ftp) ftp_close(r->ftp);
    if (r->sftp) sftp_close(r->sftp);
    if (r->smb) smb_close(r->smb);
    r->ftp = NULL;
    r->sftp = NULL;
    r->smb = NULL;
    r->lost = TRUE;
    if (!(n = rem_open(&u, err, errlen)))
        return FALSE;
    r->ftp = n->ftp;
    r->sftp = n->sftp;
    r->smb = n->smb;
    r->lost = FALSE;
    FreeVec(n);
    return TRUE;
}

/* rem_reopen() did not get one: nothing to ask */
static BOOL gone(ZRemote *r)
{
    if (r->ftp || r->sftp || r->smb)
        return FALSE;
    xstrlcpy(r->error, "Connection lost", sizeof(r->error));
    return r->lost = TRUE;
}

BOOL rem_same(ZRemote *r, const ZUrl *u)
{
    return r && !Stricmp((STRPTR)r->url.scheme, (STRPTR)u->scheme) &&
           !Stricmp((STRPTR)r->url.host, (STRPTR)u->host) &&
           r->url.port == u->port && !strcmp(r->url.user, u->user);
}

const char *rem_proto_name(ZRemote *r)
{
    return r->proto == RP_SFTP ? "SFTP" : r->proto == RP_SMB ? "SMB" : "FTP";
}

/* copy the protocol's state after a call */
static LONG done(ZRemote *r, LONG rc)
{
    if (r->ftp) {
        xstrlcpy(r->error, r->ftp->reply, sizeof(r->error));
        r->lost = r->ftp->code == 0;
    } else if (r->sftp) {
        if (rc)
            sftp_errtext(r->sftp, r->error, sizeof(r->error));
        r->lost = sftp_lost(r->sftp);
    } else if (r->smb) {
        if (rc)
            smb_errtext(r->smb, r->error, sizeof(r->error));
        r->lost = smb_lost(r->smb);
    }
    return rc;
}

LONG rem_list(ZRemote *r, const char *path, ZListing *l)
{
    if (gone(r))
        return l->error = ERROR_OBJECT_NOT_FOUND;
    if (r->ftp)
        return done(r, ftp_list(r->ftp, path, l));
    if (r->smb)
        return done(r, smb_list(r->smb, path, l, r->error, sizeof(r->error)));
    return done(r, sftp_list(r->sftp, path, l, r->error, sizeof(r->error)));
}

/* Many FTP servers say "folder" for a link to a folder where they give exact
 * listings (MLSD); only the plain listing tells them apart. Marks the links
 * in l, the listing of path. For who is going to delete what is in there:
 * FALSE, they could not be told */
BOOL rem_mark_links(ZRemote *r, const char *path, ZListing *l)
{
    ZListing t;
    ULONG i, k;
    BOOL ok;
    if (gone(r))
        return FALSE;
    if (!r->ftp || !r->ftp->mlsd)
        return TRUE;
    listing_init(&t);
    r->ftp->mlsd = FALSE;
    if ((ok = !ftp_list(r->ftp, path, &t)))
        for (i = 0; i < t.count; i++) {
            if (!(t.ent[i]->flags & ZEF_LINK))
                continue;
            for (k = 0; k < l->count; k++)
                if (!strcmp(l->ent[k]->name, t.ent[i]->name))
                    l->ent[k]->flags |= ZEF_LINK;
        }
    r->ftp->mlsd = TRUE;
    r->lost = r->ftp->code == 0;       /* the error text of before stays */
    if (!ok)
        xstrlcpy(r->error, r->ftp->reply, sizeof(r->error));
    listing_free(&t);
    return ok;
}

/* is path a link? As above */
BOOL rem_islink(ZRemote *r, const char *path)
{
    ZListing t;
    ULONG i;
    BOOL link = FALSE, was;
    char up[ZPATH_MAX], *name;
    if (gone(r) || !r->ftp)
        return FALSE;
    xstrlcpy(up, path, sizeof(up));
    if (!(name = strrchr(up, '/')) || !name[1])
        return FALSE;
    *name++ = 0;
    was = r->ftp->mlsd;
    r->ftp->mlsd = FALSE;
    listing_init(&t);
    if (!ftp_list(r->ftp, up[0] ? up : "/", &t))
        for (i = 0; i < t.count && !link; i++)
            link = !strcmp(t.ent[i]->name, name) && (t.ent[i]->flags & ZEF_LINK);
    r->ftp->mlsd = was;
    r->lost = r->ftp->code == 0;       /* the error text of before stays */
    listing_free(&t);
    return link;
}

BOOL rem_isdir(ZRemote *r, const char *path)
{
    BOOL d = FALSE;
    ULONG sz;
    if (gone(r))
        return FALSE;
    if (r->ftp) {
        d = ftp_isdir(r->ftp, path);
        r->lost = r->ftp->code == 0;       /* the error text of before stays */
        return d;
    }
    if (r->smb)
        return !done(r, smb_stat(r->smb, path, &d, &sz, NULL)) && d;
    return !done(r, sftp_stat(r->sftp, path, &d, &sz, NULL)) && d;
}

BOOL rem_stamp(ZRemote *r, const char *path, char *out, ULONG len)
{
    if (gone(r))
        return FALSE;
    if (r->ftp) {
        char sz[32];
        BOOL ok = ftp_cmd(r->ftp, "SIZE %s", path) == 213;
        xstrlcpy(sz, r->ftp->reply + 4, sizeof(sz));
        ok = ok && ftp_cmd(r->ftp, "MDTM %s", path) == 213;
        if (ok)
            snprintf(out, len, "%s %.32s", sz, r->ftp->reply + 4);
        done(r, 0);
        return ok;
    } else {
        BOOL d = FALSE;
        ULONG size, when = 0;
        LONG err = r->smb ? smb_stat(r->smb, path, &d, &size, &when) : sftp_stat(r->sftp, path, &d, &size, &when);
        if (!err)
            snprintf(out, len, "%lu %lu", (unsigned long)size, (unsigned long)when);
        return !done(r, err) && !d && when;
    }
}

BOOL rem_size(ZRemote *r, const char *path, ULONG *size)
{
    if (gone(r))
        return FALSE;
    if (r->ftp) {
        BOOL ok = ftp_cmd(r->ftp, "SIZE %s", path) == 213;
        if (ok) *size = strtoul(r->ftp->reply + 4, NULL, 10);
        done(r, 0);
        return ok;
    } else {
        BOOL d = FALSE;
        if (done(r, r->smb ? smb_stat(r->smb, path, &d, size, NULL) : sftp_stat(r->sftp, path, &d, size, NULL)))
            return FALSE;
        return !d;
    }
}

/* FTP: a transfer that broke off, though the other connection still answers */
static LONG cut_off(ZRemote *r, LONG err, volatile BOOL *abort)
{
    if (err && !*abort && (err == ERROR_NOT_A_DOS_DISK ||
                           (err == ERROR_WRITE_PROTECTED && r->ftp->code == 426)))
        r->lost = TRUE;
    return err;
}

LONG rem_get(ZRemote *r, const char *path, BPTR out, ULONG from, LONG *date, volatile BOOL *abort, volatile ULONG *bytes)
{
    LONG err;
    if (date)
        *date = 0;
    if (gone(r))
        return ERROR_OBJECT_NOT_FOUND;
    if (r->ftp)
        return cut_off(r, done(r, ftp_get(r->ftp, path, out, from, abort, bytes)), abort);
    err = r->smb ? smb_get(r->smb, path, out, from, date, abort, bytes) : sftp_get(r->sftp, path, out, from, date, abort, bytes);
    if (date)
        *date = net_local_secs(*date);
    return done(r, err);
}

LONG rem_put(ZRemote *r, const char *path, BPTR in, LONG date, volatile BOOL *abort, volatile ULONG *bytes)
{
    if (gone(r))
        return ERROR_OBJECT_NOT_FOUND;
    if (r->ftp)
        return cut_off(r, done(r, ftp_put(r->ftp, path, in, abort, bytes)), abort);
    if (r->smb)
        return done(r, smb_put(r->smb, path, in, net_utc_secs(date), abort, bytes));
    return done(r, sftp_put(r->sftp, path, in, net_utc_secs(date), abort, bytes));
}

BOOL rem_mkdir(ZRemote *r, const char *path)
{
    if (gone(r))
        return FALSE;
    if (r->ftp)
        return !done(r, ftp_cmd(r->ftp, "MKD %s", path) == 257 ? 0 : 1);
    if (r->smb)
        return !done(r, smb_op(r->smb, SOP_MKDIR, path, NULL));
    return !done(r, sftp_op(r->sftp, SOP_MKDIR, path, NULL));
}

BOOL rem_delete(ZRemote *r, const char *path)
{
    if (gone(r))
        return FALSE;
    if (r->ftp)
        return !done(r, ftp_cmd(r->ftp, "DELE %s", path) / 100 == 2 ? 0 : 1);
    if (r->smb)
        return !done(r, smb_op(r->smb, SOP_DELETE, path, NULL));
    return !done(r, sftp_op(r->sftp, SOP_DELETE, path, NULL));
}

BOOL rem_rmdir(ZRemote *r, const char *path)
{
    if (gone(r))
        return FALSE;
    if (r->ftp)
        return !done(r, ftp_cmd(r->ftp, "RMD %s", path) / 100 == 2 ? 0 : 1);
    if (r->smb)
        return !done(r, smb_op(r->smb, SOP_RMDIR, path, NULL));
    return !done(r, sftp_op(r->sftp, SOP_RMDIR, path, NULL));
}

BOOL rem_rename(ZRemote *r, const char *from, const char *to)
{
    if (gone(r))
        return FALSE;
    if (r->ftp) {
        BOOL ok = ftp_cmd(r->ftp, "RNFR %s", from) == 350 && ftp_cmd(r->ftp, "RNTO %s", to) / 100 == 2;
        done(r, 0);
        return ok;
    }
    if (r->smb)
        return !done(r, smb_op(r->smb, SOP_RENAME, from, to));
    return !done(r, sftp_op(r->sftp, SOP_RENAME, from, to));
}

/* a connected TCP socket for the calling task, or -1 (err set) */
LONG net_connect(const char *host, UWORD port, char *err, ULONG errlen)
{
    ULONG addr;
    if (!zsock_open()) {
        snprintf(err, errlen, "No TCP/IP stack is running (bsdsocket.library)");
        return -1;
    }
    if ((addr = resolve(host)) == INADDR_NONE) {
        snprintf(err, errlen, "Unknown host \"%s\"", host);
        return -1;
    }
    return tcp_connect(addr, port, err, errlen);
}

void net_closesocket(LONG s)
{
    if (s >= 0)
        CloseSocket(s);
}

void net_nonblock(LONG s, BOOL on)
{
    LONG v = on;
    IoctlSocket(s, FIONBIO, (char *)&v);
}
