/*
 * Which TCP/IP stack is this, and what can it do? For ZorroNet and
 * ZorroMeter; include it after the bsdsocket headers. The caller opens
 * bsdsocket.library (version 3 is enough) and passes it.
 *
 * Whether the interfaces can be listed and set is asked, not guessed from
 * the name: Roadshow, AmiTCP_NG and AmiNetXDuo all say yes and take the
 * same commands and files. Miami, Genesis, AmiTCP and the emulation in
 * UAE have settings of their own; there only the socket calls are used.
 */
#ifndef ZORRO_STACK_H
#define ZORRO_STACK_H

#include <exec/execbase.h>
#include <string.h>
#include <stdio.h>

enum { TS_NONE, TS_ROADSHOW, TS_AMITCP_NG, TS_NETXDUO, TS_MIAMI, TS_GENESIS, TS_AMITCP,
       TS_BSDNET, TS_WIRE, TS_UAE, TS_OTHER };

typedef struct {
    int  kind;
    BOOL api;                   /* interfaces, routes and DNS through the library */
    char name[48];              /* "AmiTCP_NG 4.1.8" */
} TcpStack;

/* "<name> <version>" out of an identification such as
 * "... Roadshow 1.15 68020+ version"; just the name without a number */
static void ts_version(const char *at, const char *name, char *out, ULONG len)
{
    ULONG n;
    const char *p = at + strlen(name);
    n = snprintf(out, len, "%s", name);
    while (*p == ' ')
        p++;
    if (*p < '0' || *p > '9' || n >= len - 2)
        return;
    out[n++] = ' ';
    while (n < len - 1 && ((*p >= '0' && *p <= '9') || (*p == '.' && p[1] >= '0' && p[1] <= '9') ||
                           (*p >= 'a' && *p <= 'z')))
        out[n++] = *p++;
    out[n] = 0;
}

static void stack_ident(struct Library *base, TcpStack *t)
{
    char id[160];
    const char *p;
    LONG miami = 0;
    BOOL genesis;
    ULONG yes = 0;

    memset(t, 0, sizeof(*t));
    if (!base) {
        strcpy(t->name, "none");
        return;
    }
    id[0] = 0;
    if (base->lib_IdString) {
        strncpy(id, (char *)base->lib_IdString, sizeof(id) - 1);
        id[sizeof(id) - 1] = 0;
    }
    /* looked for, never opened: opening one of these could start a stack */
    Forbid();
    {
        struct Library *m = (struct Library *)FindName(&SysBase->LibList, (STRPTR)"miami.library");
        if (m)
            miami = m->lib_Version;
        genesis = FindName(&SysBase->LibList, (STRPTR)"genesis.library") != NULL;
    }
    Permit();

    if ((p = strstr(id, "AmiTCP_NG"))) {
        t->kind = TS_AMITCP_NG;
        ts_version(p, "AmiTCP_NG", t->name, sizeof(t->name));
    } else if (strstr(id, "AmiNetXDuo")) {
        t->kind = TS_NETXDUO;
        strcpy(t->name, "AmiNetXDuo");
        if ((p = strstr(id, "bsdsocket.library "))) {
            ts_version(p, "bsdsocket.library", t->name, sizeof(t->name));
            if (strlen(t->name) > 18) {
                char v[24];
                snprintf(v, sizeof(v), "%s", t->name + 18);
                snprintf(t->name, sizeof(t->name), "AmiNetXDuo %s", v);
            } else
                strcpy(t->name, "AmiNetXDuo");
        }
    } else if ((p = strstr(id, "Roadshow"))) {
        t->kind = TS_ROADSHOW;
        ts_version(p, "Roadshow", t->name, sizeof(t->name));
    } else if (strstr(id, "BSDNet")) {
        t->kind = TS_BSDNET;
        strcpy(t->name, "AmiBSDNet");
    } else if (miami) {
        STRPTR rel = NULL;
        const char *n = miami >= 21 ? "MiamiDx" : "Miami";
        t->kind = TS_MIAMI;
        strcpy(t->name, n);
        /* "MiamiDeluxe 1.0c (10.04.2000)" */
        if (SocketBaseTags(SBTM_GETREF(SBTC_RELEASESTRPTR), (ULONG)&rel, TAG_DONE) == 0 && rel &&
            (p = strchr((char *)rel, ' '))) {
            char v[60];
            snprintf(v, sizeof(v), "%s%s", n, p);
            ts_version(v, n, t->name, sizeof(t->name));
        }
    } else if (genesis) {
        t->kind = TS_GENESIS;
        strcpy(t->name, "Genesis");
    } else if (strstr(id, "TheWire")) {
        t->kind = TS_WIRE;
        strcpy(t->name, "TheWire");
    } else if (!strncmp(id, "UAE", 3)) {
        t->kind = TS_UAE;
        strcpy(t->name, "UAE's own network");
    } else if (strstr(id, "AmiTCP")) {
        t->kind = TS_AMITCP;
        strcpy(t->name, "AmiTCP");
    } else {
        t->kind = TS_OTHER;
        snprintf(t->name, sizeof(t->name), "bsdsocket.library %ld.%ld", (long)base->lib_Version,
                 (long)base->lib_Revision);
    }

    /* QueryInterfaceTagList and friends are above -456 in the table */
    if (base->lib_NegSize >= 600) {
        if (SocketBaseTags(SBTM_GETREF(SBTC_HAVE_INTERFACE_API), (ULONG)&yes, TAG_DONE) == 0 && yes)
            t->api = TRUE;
        else if (t->kind == TS_ROADSHOW)
            t->api = TRUE;              /* the first ones did not know the question */
    }
}

#endif
