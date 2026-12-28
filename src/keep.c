/*
 * Zorro - names and passwords of servers, kept if the user wants it.
 *
 * They are in ENVARC:Zorro/Logins, encrypted with ChaCha20 and sealed with
 * Poly1305 (RFC 8439; written here, so that SMB needs no AmiSSL for it):
 *   "ZLG1", 12 bytes that are others each time, the encrypted text, 16 bytes
 * The text has a line for each: scheme, host, port, user and password, with
 * tabs between.
 *
 * The key is 32 random bytes, made the first time and so different on every
 * Amiga. It is in S:Zorro.key and not with the rest: a copy of ENVARC: alone
 * opens nothing. Who can read the whole disk can read the passwords too; the
 * guide says so.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <intuition/intuitionbase.h>
#include <hardware/custom.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "zorro.h"
#include "net.h"

#define K_FILE  "ENVARC:Zorro/Logins"
#define K_KEY   "S:Zorro.key"
#define K_MAX   16384           /* the file, at most */
#define K_HEAD  16
#define K_LINE  360

extern struct IntuitionBase *IntuitionBase;

#include "seal.h"

static void wipe(void *p, ULONG n)
{
    volatile UBYTE *b = p;
    while (n--) *b++ = 0;
}

/* ------------------------------------------------------------------ */
/* random bytes                                                        */

static ULONG pool[8];           /* all that was gathered since Zorro began */
static ULONG stirs;

/* n bytes that nobody can foretell well go into the pool */
static void stir(const void *p, ULONG n)
{
    const UBYTE *b = p;
    ULONG out[16], nonce[3], i;
    while (n) {
        for (i = 0; i < 32 && n; i++, n--)
            ((UBYTE *)pool)[i] ^= *b++;
        nonce[0] = 0x5A6F7272; nonce[1] = 0x6F506F6F; nonce[2] = 0x6C;
        chacha_block(pool, ++stirs, nonce, out);
        for (i = 0; i < 8; i++) pool[i] = out[i];
    }
    wipe(out, sizeof(out));
}

/* the moment: called for each key in the password window and each time the
 * key or the file is made. The beam and the clock have small steps, so when
 * exactly somebody presses a key is not known */
void keep_stir(void)
{
    struct { ULONG v[12]; struct DateStamp d; } s;
    volatile struct Custom *cc = (volatile struct Custom *)0xDFF000;
    static ULONG calls;
    s.v[0] = ++calls;
    s.v[1] = ((ULONG)cc->vposr << 16) | cc->vhposr;
    s.v[2] = IntuitionBase->Seconds;
    s.v[3] = IntuitionBase->Micros;
    s.v[4] = ((ULONG)(UWORD)IntuitionBase->MouseX << 16) | (UWORD)IntuitionBase->MouseY;
    s.v[5] = AvailMem(MEMF_ANY);
    s.v[6] = AvailMem(MEMF_LARGEST);
    s.v[7] = SysBase->IdleCount;
    s.v[8] = SysBase->DispCount;
    s.v[9] = (ULONG)FindTask(NULL) ^ (ULONG)&s;
    s.v[10] = *(volatile UBYTE *)0xBFE401 | (*(volatile UBYTE *)0xBFD400 << 8) | (*(volatile UBYTE *)0xBFD600 << 16);
    s.v[11] = GetUniqueID();
    DateStamp(&s.d);
    stir(&s, sizeof(s));
}

static void random_bytes(void *p, ULONG n)
{
    ULONG out[16], nonce[3] = { 0x5A6F7272, 0x6F4F7574, 0 }, i;
    UBYTE *b = p;
    /* the disk and the other tasks take a time that is never the same */
    for (i = 0; i < 64; i++) {
        volatile ULONG k;
        BPTR l = i & 3 ? 0 : Lock((STRPTR)"SYS:", SHARED_LOCK);
        if (l) {
            char room[sizeof(struct InfoData) + 4];
            struct InfoData *id = (struct InfoData *)(((ULONG)room + 3) & ~3UL);
            if (Info(l, id)) stir(id, sizeof(*id));
            UnLock(l);
        }
        for (k = 0; k < 40 + (pool[0] & 255); k++) ;
        if (!(i & 15)) Delay(1);
        keep_stir();
    }
    while (n) {
        ULONG k = n < 32 ? n : 32;
        chacha_block(pool, ++stirs, nonce, out);
        memcpy(b, out + 8, k);
        for (i = 0; i < 8; i++) pool[i] = out[i];       /* what was given out cannot be found again */
        b += k;
        n -= k;
    }
    wipe(out, sizeof(out));
}

/* ------------------------------------------------------------------ */
/* the key and the file                                                */

/* 1: here it is, 0: there is none, -1: there is one but it does not read now:
 * no new one may be made then, it would lock out all that is kept */
static int read_key(ULONG *key)
{
    BPTR f = Open((STRPTR)K_KEY, MODE_OLDFILE);
    LONG n;
    if (!f)
        return IoErr() == ERROR_OBJECT_NOT_FOUND ? 0 : -1;
    n = Read(f, key, 32);
    Close(f);
    return n == 32 ? 1 : n < 0 ? -1 : 0;
}

/* the key, made if there is none */
static BOOL get_key(ULONG *key)
{
    BPTR f;
    LONG n = read_key(key);
    if (n)
        return n > 0;
    random_bytes(key, 32);
    if (!(f = Open((STRPTR)K_KEY, MODE_NEWFILE)))
        return FALSE;
    n = Write(f, key, 32);
    if (!Close(f) || n != 32) {
        DeleteFile((STRPTR)K_KEY);
        return FALSE;
    }
    SetProtection((STRPTR)K_KEY, 1 << 7 | FIBF_EXECUTE);
    return TRUE;
}

/* the text of the file (FreeVec it with drop()), "" when there is none or it
 * cannot be opened any more (another key). NULL: no memory, or the disk does
 * not read: then nothing may be written, or all that is kept would be lost */
static char *load(void)
{
    ULONG key[8];
    char *t = AllocVec(K_MAX + K_LINE, MEMF_ANY | MEMF_CLEAR);
    UBYTE *b = AllocVec(K_MAX, MEMF_ANY);
    BPTR f;
    LONG n = 0;
    BOOL ok = t && b;
    if (ok && !(f = safe_read(K_FILE)))
        ok = IoErr() == ERROR_OBJECT_NOT_FOUND || IoErr() == ERROR_DIR_NOT_FOUND;
    else if (ok) {
        n = Read(f, b, K_MAX);
        Close(f);
        ok = n >= 0;
        if (n > K_HEAD + 16 && n < K_MAX && !memcmp(b, "ZLG1", 4)) {
            int k = read_key(key);
            ULONG nonce[3];
            memcpy(nonce, b + 4, 12);
            n -= K_HEAD + 16;
            if (k < 0)
                ok = FALSE;
            else if (k && unseal(key, nonce, b + K_HEAD, n, b + K_HEAD + n))
                memcpy(t, b + K_HEAD, n);
        }
        wipe(key, sizeof(key));
        wipe(b, K_MAX);
    }
    FreeVec(b);
    if (!ok) {
        FreeVec(t);
        t = NULL;
    }
    return t;
}

static void drop(char *t)
{
    if (t) {
        wipe(t, K_MAX + K_LINE);
        FreeVec(t);
    }
}

static BOOL save(const char *t)
{
    ULONG key[8], nonce[3], n = strlen(t);
    UBYTE *b;
    BPTR f;
    BOOL ok = FALSE;
    if (!n)
        return DeleteFile((STRPTR)K_FILE) || IoErr() == ERROR_OBJECT_NOT_FOUND;
    if (n + K_HEAD + 16 >= K_MAX || !(b = AllocVec(n + K_HEAD + 16, MEMF_ANY)))
        return FALSE;
    if (get_key(key)) {
        random_bytes(nonce, 12);
        memcpy(b, "ZLG1", 4);
        memcpy(b + 4, nonce, 12);
        memcpy(b + K_HEAD, t, n);
        seal(key, nonce, b + K_HEAD, n, b + K_HEAD + n);
        if ((f = CreateDir((STRPTR)"ENVARC:Zorro")))
            UnLock(f);
        ok = safe_write(K_FILE, (char *)b, n + K_HEAD + 16);
    }
    wipe(key, sizeof(key));
    wipe(b, n + K_HEAD + 16);
    FreeVec(b);
    return ok;
}

/* ------------------------------------------------------------------ */
/* the lines                                                           */

/* the next field of a line, its end made 0 */
static char *field(char **s)
{
    char *a = *s, *e = a;
    while (*e && *e != '\t' && *e != '\n') e++;
    if (*e) *e++ = 0;
    *s = e;
    return a;
}

/* a line into u; the line itself is destroyed */
static void split(char *s, ZUrl *u)
{
    memset(u, 0, sizeof(*u));
    xstrlcpy(u->scheme, field(&s), sizeof(u->scheme));
    xstrlcpy(u->host, field(&s), sizeof(u->host));
    u->port = atoi(field(&s));
    xstrlcpy(u->user, field(&s), sizeof(u->user));
    xstrlcpy(u->pass, field(&s), sizeof(u->pass));
}

static BOOL same_server(const ZUrl *a, const ZUrl *b)
{
    return a->port == b->port && !Stricmp((STRPTR)a->scheme, (STRPTR)b->scheme) &&
           !Stricmp((STRPTR)a->host, (STRPTR)b->host);
}

/* each line in turn: FALSE at the end */
static BOOL line(char **s, ZUrl *u)
{
    char one[K_LINE], *e;
    if (!**s)
        return FALSE;
    if (!(e = strchr(*s, '\n')))
        e = *s + strlen(*s);
    memset(one, 0, sizeof(one));
    memcpy(one, *s, e - *s < K_LINE - 1 ? e - *s : K_LINE - 1);
    split(one, u);
    wipe(one, sizeof(one));
    *s = *e ? e + 1 : e;
    return TRUE;
}

/* what is kept for this server (of this user, or anyuser: of the last one
 * that was kept); the password, and the user, go into u */
BOOL keep_get(ZUrl *u, BOOL anyuser)
{
    char *t = load(), *s = t;
    ZUrl *k = AllocVec(sizeof(*k), MEMF_ANY);
    BOOL ok = FALSE;
    while (t && k && !ok && line(&s, k))
        if (same_server(k, u) && (anyuser || !strcmp(k->user, u->user))) {
            xstrlcpy(u->user, k->user, sizeof(u->user));
            xstrlcpy(u->pass, k->pass, sizeof(u->pass));
            ok = TRUE;
        }
    if (k) wipe(k, sizeof(*k));
    FreeVec(k);
    drop(t);
    return ok;
}

/* keep it (put), or forget it; u NULL: forget all */
BOOL keep_put(const ZUrl *u, BOOL put)
{
    char *t, *n, *s, *from;
    ZUrl *k;
    BOOL ok = FALSE, had = FALSE;
    if (!u) {
        ok = save("");
        DeleteFile((STRPTR)K_KEY);              /* the next ones get a new key */
        return ok;
    }
    /* (a tab in a password: it cannot be kept, better than kept wrong) */
    if (put && (strpbrk(u->pass, "\t\n") || strpbrk(u->user, "\t\n") || strpbrk(u->host, "\t\n")))
        return FALSE;
    t = load();
    n = AllocVec(K_MAX + K_LINE, MEMF_ANY | MEMF_CLEAR);
    k = AllocVec(sizeof(*k), MEMF_ANY);
    if (t && n && k) {
        char *o = n;
        if (put)        /* the last one first */
            o += snprintf(o, K_LINE, "%s\t%s\t%ld\t%s\t%s\n", u->scheme, u->host, (long)u->port, u->user, u->pass);
        for (s = from = t; line(&s, k); from = s) {
            if (same_server(k, u) && !strcmp(k->user, u->user)) {
                had = TRUE;
                continue;
            }
            if (o - n + (s - from) < K_MAX) {
                memcpy(o, from, s - from);
                o += s - from;
            }
        }
        *o = 0;
        ok = put || had ? save(n) : TRUE;
    }
    if (k) wipe(k, sizeof(*k));
    FreeVec(k);
    drop(t);
    drop(n);
    return ok;
}

/* for the user to read: "smb://name@host", one in each line. How many */
LONG keep_list(char *out, ULONG len)
{
    char *t = load(), *s = t;
    ZUrl *k = AllocVec(sizeof(*k), MEMF_ANY);
    LONG n = 0;
    ULONG at = 0;
    out[0] = 0;
    while (t && k && line(&s, k)) {
        char a[240];
        url_format(k, "", a, sizeof(a));
        if (at + strlen(a) + 2 < len)
            at += snprintf(out + at, len - at, "%s%s", n ? "\n" : "", a);
        n++;
    }
    if (k) wipe(k, sizeof(*k));
    FreeVec(k);
    drop(t);
    return n;
}
