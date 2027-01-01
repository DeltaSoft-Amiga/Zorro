/*
 * Zorro - the connections that are saved with a name (ENVARC:Zorro/Servers:
 * "name TAB key file TAB address" in each line, never a password: those are
 * in keep.c) and the settings of SSH (ENVARC:Zorro/ssh/config, sshcfg.c).
 * The window is in connwin.c. Any task may call these.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <string.h>

#include "zorro.h"
#include "net.h"
#include "conn.h"

/* a whole text file, with a 0 at its end (FreeVec it); NULL: there is none */
char *conn_read(const char *file, LONG max)
{
    BPTR f = safe_read(file);
    char *t;
    LONG n = 0;
    if (!f)
        return NULL;
    if ((t = AllocVec(max + 1, MEMF_ANY))) {
        n = Read(f, t, max);
        t[n > 0 ? n : 0] = 0;
    }
    Close(f);
    return t;
}

/* what the SSH settings say about the name in u: into h. FALSE: nothing */
BOOL conn_ssh(const ZUrl *u, SshHost *h)
{
    char *t;
    BOOL ok = FALSE;
    memset(h, 0, sizeof(*h));
    if (!Stricmp((STRPTR)u->scheme, (STRPTR)"sftp") && (t = conn_read(CONN_SSH, CONN_MAX))) {
        ok = ssh_lookup(t, u->host, h) != 0;
        FreeVec(t);
    }
    return ok;
}

/* no name in the address: the one of the SSH settings */
void conn_user(ZUrl *u)
{
    SshHost *h;
    if (strcmp(u->user, "anonymous") || !(h = AllocVec(sizeof(*h), MEMF_ANY)))
        return;
    if (conn_ssh(u, h) && h->user[0])
        xstrlcpy(u->user, h->user, sizeof(u->user));
    FreeVec(h);
}

/* the next line of Servers: its three parts, each ended with a 0 */
BOOL conn_line(char **at, char **name, char **key, char **url)
{
    while (**at) {
        char *s = *at, *e = strchr(s, '\n'), *k, *a;
        if (e) *e++ = 0;
        else e = s + strlen(s);
        *at = e;
        if (*s == '#' || !(k = strchr(s, '\t')) || !(a = strchr(k + 1, '\t')))
            continue;
        *k++ = 0;
        *a++ = 0;
        *name = s; *key = k; *url = a;
        return TRUE;
    }
    return FALSE;
}

/* the key file that was saved for this server and user */
BOOL conn_key(const ZUrl *u, char *out, ULONG len)
{
    char *t = conn_read(CONN_FILE, CONN_MAX), *at = t, *name, *key, *url;
    ZUrl *v = AllocVec(sizeof(*v), MEMF_ANY);
    BOOL ok = FALSE;
    out[0] = 0;
    while (t && v && !ok && conn_line(&at, &name, &key, &url)) {
        if (!*key || !url_parse(url, v) || Stricmp((STRPTR)v->scheme, (STRPTR)u->scheme) ||
            Stricmp((STRPTR)v->host, (STRPTR)u->host) || v->port != u->port ||
            (strcmp(v->user, u->user) && strcmp(v->user, "anonymous")))
            continue;
        xstrlcpy(out, key, len);
        ok = TRUE;
    }
    FreeVec(v);
    FreeVec(t);
    return ok;
}
