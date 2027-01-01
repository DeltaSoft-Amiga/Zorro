/*
 * Zorro - Go/Connect to Server...: an address, or one of the connections
 * that are saved, or a name of the SSH settings (conn.c).
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <intuition/icclass.h>
#include <intuition/gadgetclass.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/string.h>
#include <gadgets/listbrowser.h>
#include <images/label.h>
#include <libraries/asl.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/asl.h>
#include <proto/utility.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/string.h>
#include <proto/listbrowser.h>
#include <proto/label.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "net.h"
#include "conn.h"
#include "strfield.h"

enum { G_LIST = 1, G_URL, G_NAME, G_KEY, G_PICK, G_CONNECT, G_SAVE, G_DELETE, G_CANCEL };

#define ROWS  200
#define NLEN  64
#define KLEN  108

typedef struct {
    char name[NLEN];
    char key[KLEN];
    char *url;                          /* in its own memory; NULL: of the SSH settings */
} Row;

typedef struct {
    Row  *row;
    LONG  n, saved;                     /* the saved ones are first */
    struct List l;
    Object *wo, *lb, *url, *name, *key;
    struct Window *w;
} Conn;

static struct ColumnInfo cols[] = {
    { 35, (STRPTR)"Name", CIF_WEIGHTED | CIF_DRAGGABLE },
    { 65, (STRPTR)"Address", CIF_WEIGHTED },
    { -1, (STRPTR)~0, -1 }
};

static void free_rows(Conn *c)
{
    LONG i;
    for (i = 0; i < c->n; i++)
        FreeVec(c->row[i].url);
    c->n = c->saved = 0;
}

static BOOL add(Conn *c, const char *name, const char *key, const char *url)
{
    Row *r = &c->row[c->n];
    LONG k = c->saved;
    if (c->n >= ROWS)
        return FALSE;
    memset(r, 0, sizeof(*r));
    if (url) {
        Row x;
        if (!(r->url = AllocVec(strlen(url) + 1, MEMF_ANY)))
            return FALSE;
        strcpy(r->url, url);
        xstrlcpy(r->name, name, NLEN);
        xstrlcpy(r->key, key, KLEN);
        /* by name */
        x = *r;
        while (k > 0 && Stricmp((STRPTR)c->row[k - 1].name, (STRPTR)x.name) > 0) {
            c->row[k] = c->row[k - 1];
            k--;
        }
        c->row[k] = x;
        c->saved++;
    } else
        xstrlcpy(r->name, name, NLEN);
    c->n++;
    return TRUE;
}

static void add_ssh(void *h, const char *name)
{
    Conn *c = h;
    LONG i;
    if (strlen(name) >= NLEN)
        return;
    for (i = c->saved; i < c->n; i++)
        if (!Stricmp((STRPTR)c->row[i].name, (STRPTR)name))
            return;
    add(c, name, "", NULL);
}

static void load_rows(Conn *c)
{
    char *t, *at, *name, *key, *url;
    free_rows(c);
    if ((t = conn_read(CONN_FILE, CONN_MAX))) {
        for (at = t; conn_line(&at, &name, &key, &url); )
            add(c, name, key, url);
        FreeVec(t);
    }
    if ((t = conn_read(CONN_SSH, CONN_MAX))) {
        ssh_names(t, add_ssh, c);
        FreeVec(t);
    }
}

static BOOL save_rows(Conn *c)
{
    char *t = AllocVec(CONN_MAX, MEMF_ANY);
    BPTR l;
    LONG i, n;
    BOOL ok = TRUE;
    if (!t)
        return FALSE;
    n = snprintf(t, CONN_MAX, "# Zorro: saved connections\n");
    for (i = 0; i < c->saved && ok; i++) {
        Row *r = &c->row[i];
        if (n + strlen(r->name) + strlen(r->key) + strlen(r->url) + 4 > CONN_MAX)
            ok = FALSE;                 /* all of it or nothing */
        else
            n += snprintf(t + n, CONN_MAX - n, "%s\t%s\t%s\n", r->name, r->key, r->url);
    }
    if (ok) {
        if ((l = CreateDir((STRPTR)"ENVARC:Zorro"))) UnLock(l);
        ok = safe_write(CONN_FILE, t, n);
    }
    FreeVec(t);
    return ok;
}

static void fill(Conn *c, LONG sel)
{
    struct Node *n;
    LONG i;
    if (c->w)
        SetGadgetAttrs((struct Gadget *)c->lb, c->w, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
    FreeListBrowserList(&c->l);
    NewList(&c->l);
    for (i = 0; i < c->n; i++) {
        Row *r = &c->row[i];
        if ((n = AllocListBrowserNode(2, LBNA_Column, 0, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)r->name,
                                      LBNA_Column, 1, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)(r->url ? r->url : "(SSH settings)"),
                                      TAG_DONE)))
            AddTail(&c->l, n);
    }
    if (c->w)
        SetGadgetAttrs((struct Gadget *)c->lb, c->w, NULL, LISTBROWSER_Labels, (ULONG)&c->l,
                       LISTBROWSER_ColumnTitles, c->n > 0, LISTBROWSER_Selected, sel, LISTBROWSER_MakeVisible, sel < 0 ? 0 : sel, TAG_DONE);
}

static void get(Object *o, char *out, ULONG len)
{
    STRPTR s = NULL;
    LONG n;
    GetAttr(STRINGA_TextVal, o, (ULONG *)&s);
    while (s && *s == ' ')
        s++;
    xstrlcpy(out, s ? (char *)s : "", len);
    for (n = strlen(out); n && out[n - 1] == ' '; )
        out[--n] = 0;
}

/* The field begins with "ftp://", and a whole address may be typed behind it */
static void get_url(Conn *c, char *url, ULONG len)
{
    char *p, *q;
    get(c->url, url, len);
    while ((p = strstr(url, "://")) && url_is_remote(p + 3)) {
        for (q = url, p += 3; (*q++ = *p++); )
            ;
    }
}

static void set(Conn *c, Object *o, const char *s)
{
    SetGadgetAttrs((struct Gadget *)o, c->w, NULL, STRINGA_TextVal, (ULONG)s, STRINGA_BufferPos, 0, TAG_DONE);
}

/* the address as it is kept: without a password. FALSE: it is none */
static BOOL tidy(const char *typed, char *url, ULONG len)
{
    ZUrl *u = AllocVec(sizeof(*u), MEMF_ANY);
    BOOL ok = u && url_is_remote(typed) && url_parse(typed, u) && !strpbrk(typed, "\t\n");
    /* (one that is not understood may still have a password in it) */
    if (ok && (!u->port || !strncmp(u->path, "//", 2) || strstr(u->path, "://") ||
               (!strcmp(u->user, "anonymous") && strchr(strstr(typed, "://") + 3, ':') && strchr(u->path, '@'))))
        ok = FALSE;                     /* (name:12/34@host: a password with a / in it) */
    if (ok)
        url_format(u, u->path, url, len);
    if (u)
        memset(u, 0, sizeof(*u));
    FreeVec(u);
    return ok;
}

/* keeps what is in the fields; the row, or -1 */
static LONG keep(Conn *c, const char *typed)
{
    static char url[ZPATH_MAX];
    char name[NLEN], key[KLEN];
    LONG i;
    get(c->name, name, sizeof(name));
    get(c->key, key, sizeof(key));
    if (!tidy(typed, url, sizeof(url))) {
        gui_message("Zorro - Connect to Server", "This is not the address of a server.\n\n"
                    "It looks like one of these:\nftp://host/path\nsftp://user@host/path\nsmb://user@host/share");
        return -1;
    }
    if (strpbrk(key, "\t\n") || strpbrk(name, "\t\n"))
        return -1;
    if (!name[0]) {
        ZUrl *u = AllocVec(sizeof(*u), MEMF_ANY);
        if (u && url_parse(url, u))
            xstrlcpy(name, u->host, sizeof(name));
        FreeVec(u);
    }
    if (name[0] == '#')
        name[0] = ' ';                  /* (it would be a remark) */
    for (i = 0; i < c->saved; i++)
        if (!Stricmp((STRPTR)c->row[i].name, (STRPTR)name)) {
            /* the same name: this is how it is now */
            FreeVec(c->row[i].url);
            memmove(&c->row[i], &c->row[i + 1], (c->n - i - 1) * sizeof(Row));
            c->n--;
            c->saved--;
            break;
        }
    if (c->n == ROWS && c->saved < c->n)
        c->n--;                         /* one of the SSH settings makes room */
    /* the SSH ones move up: a saved one goes in front of them */
    if (c->n < ROWS) {
        LONG ssh = c->n - c->saved;
        Row *t = ssh ? AllocVec(ssh * sizeof(Row), MEMF_ANY) : NULL;
        BOOL ok;
        if (ssh && !t) {
            load_rows(c);
            fill(c, -1);
            return -1;
        }
        if (t) memcpy(t, &c->row[c->saved], ssh * sizeof(Row));
        c->n = c->saved;
        ok = add(c, name, key, url);
        if (t) memcpy(&c->row[c->n], t, ssh * sizeof(Row));
        c->n += ssh;
        FreeVec(t);
        if (ok && save_rows(c)) {
            for (i = 0; i < c->saved && Stricmp((STRPTR)c->row[i].name, (STRPTR)name); i++)
                ;
            fill(c, i);
            set(c, c->name, name);
            return i;
        }
    }
    load_rows(c);                       /* what is really kept */
    fill(c, -1);
    gui_message("Zorro - Connect to Server", "The connection could not be saved.");
    return -1;
}

static void show(Conn *c, Row *r)
{
    static char a[NLEN + 16];
    snprintf(a, sizeof(a), "sftp://%s/", r->name);
    set(c, c->url, r->url ? r->url : a);
    set(c, c->name, r->name);
    set(c, c->key, r->key);
}

static void pick_key(Conn *c)
{
    struct Library *AslBase = OpenLibrary((STRPTR)"asl.library", 39);
    struct FileRequester *fr;
    char path[ZPATH_MAX];
    if (!AslBase)
        return;
    if ((fr = AllocAslRequestTags(ASL_FileRequest,
                                  ASLFR_TitleText, (ULONG)"Private key for this server",
                                  ASLFR_InitialDrawer, (ULONG)"ENVARC:Zorro/ssh",
                                  TAG_DONE))) {
        if (AslRequestTags(fr, ASLFR_Window, (ULONG)c->w, ASLFR_SleepWindow, TRUE, TAG_DONE) && fr->fr_File[0]) {
            xstrlcpy(path, (char *)fr->fr_Drawer, sizeof(path));
            if (AddPart((STRPTR)path, fr->fr_File, sizeof(path)) && strlen(path) < KLEN)
                set(c, c->key, path);
            else
                DisplayBeep(zscr);
        }
        FreeAslRequest(fr);
    }
    CloseLibrary(AslBase);
}

/* the key in the field is the one that will be used */
static BOOL key_known(Conn *c, const char *typed)
{
    char key[KLEN], now[KLEN];
    ZUrl *u;
    BOOL ok = TRUE;
    get(c->key, key, sizeof(key));
    if (!key[0] || Strnicmp((STRPTR)typed, (STRPTR)"sftp:", 5) || !(u = AllocVec(sizeof(*u), MEMF_ANY)))
        return TRUE;
    if (url_parse(typed, u))
        ok = conn_key(u, now, sizeof(now)) && !strcmp(now, key);
    memset(u, 0, sizeof(*u));
    FreeVec(u);
    return ok;
}

BOOL conn_window(char *url, ULONG len)
{
    static char last[ZPATH_MAX] = "ftp://";
    Conn *c = AllocVec(sizeof(*c), MEMF_ANY | MEMF_CLEAR);
    Object *root;
    LONG wd, ht;
    BOOL ok = FALSE, done = FALSE;

    if (!c || !(c->row = AllocVec(ROWS * sizeof(Row), MEMF_ANY))) {
        FreeVec(c);
        return FALSE;
    }
    NewList(&c->l);
    load_rows(c);
    fill(c, -1);
    wd = zscr->Width < 560 ? zscr->Width : 520;
    ht = zscr->Height < 300 ? zscr->Height - zscr->BarHeight - 1 : 290;
    c->wo = WindowObject,
        WA_Title, (ULONG)"Zorro - Connect to Server",
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Left, gui_mid_x(wd), WA_Top, gui_mid_y(ht), WA_Width, wd, WA_Height, ht,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_ParentGroup, root = VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, c->lb = ListBrowserObject,
                GA_ID, G_LIST, GA_RelVerify, TRUE,
                LISTBROWSER_ColumnInfo, (ULONG)cols,
                LISTBROWSER_ColumnTitles, c->n > 0,     /* (without rows they would be empty) */
                LISTBROWSER_Labels, (ULONG)&c->l,
                LISTBROWSER_ShowSelected, TRUE,
            End,
            CHILD_MinHeight, zscr->Font->ta_YSize * 5,
            LAYOUT_AddChild, c->url = StringObject,
                GA_ID, G_URL, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                STRINGA_TextVal, (ULONG)last, STRINGA_BufferPos, strlen(last), STRINGA_MaxChars, ZPATH_MAX - 1,
            End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Address:", End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, c->name = StringObject,
                GA_ID, G_NAME, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                STRINGA_TextVal, (ULONG)"", STRINGA_MaxChars, NLEN - 1,
            End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Name:", End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, c->key = StringObject,
                    GA_ID, G_KEY, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                    STRINGA_TextVal, (ULONG)"", STRINGA_MaxChars, KLEN - 1,
                End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_PICK, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"C_hoose...", End,
                CHILD_WeightedWidth, 0,
            End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"SSH key:", End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_CONNECT, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Connect", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_SAVE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Save", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_DELETE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Delete", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_CANCEL, GA_RelVerify, TRUE, GA_Text, (ULONG)"C_ancel", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (c->wo && (c->w = RA_OpenWindow(c->wo))) {
        ULONG sig = 0;
        GetAttr(WINDOW_SigMask, c->wo, &sig);
        gui_busy(TRUE);
        ActivateLayoutGadget((struct Gadget *)root, c->w, NULL, (ULONG)c->url);
        while (!done) {
            ULONG m;
            UWORD code;
            gui_wait(sig, c->w);
            while (!done && (m = RA_HandleInput(c->wo, &code)) != WMHI_LASTMSG) {
                ULONG act = 0, ev = 0;
                LONG sel = -1;
                switch (m & WMHI_CLASSMASK) {
                case WMHI_CLOSEWINDOW:
                    done = TRUE;
                    break;
                case WMHI_RAWKEY:
                    if (code == 0x45) done = TRUE;                          /* Esc */
                    else if (code == 0x44 || code == 0x43) act = G_CONNECT; /* Return */
                    break;
                case WMHI_GADGETUP:
                    act = m & WMHI_GADGETMASK;
                    if (act == G_URL || act == G_NAME || act == G_KEY)
                        act = code == 9 ? 0 : G_CONNECT;
                    break;
                }
                GetAttr(LISTBROWSER_Selected, c->lb, (ULONG *)&sel);
                if (sel >= c->n)
                    sel = -1;
                switch (act) {
                case G_LIST:
                    if (sel < 0)
                        break;
                    show(c, &c->row[sel]);
                    GetAttr(LISTBROWSER_RelEvent, c->lb, &ev);
                    if (ev != LBRE_DOUBLECLICK)
                        break;
                    /* fall through */
                case G_CONNECT:
                    get_url(c, url, len);
                    if (!key_known(c, url) && keep(c, url) < 0)
                        break;          /* a key is kept with its server */
                    ok = done = TRUE;
                    break;
                case G_SAVE:
                    get_url(c, url, len);
                    keep(c, url);
                    break;
                case G_PICK:
                    pick_key(c);
                    break;
                case G_DELETE:
                    if (sel < 0)
                        DisplayBeep(zscr);
                    else if (sel >= c->saved)
                        gui_message("Zorro - Connect to Server", "This name is in the SSH settings:\n" CONN_SSH);
                    else {
                        FreeVec(c->row[sel].url);
                        memmove(&c->row[sel], &c->row[sel + 1], (c->n - sel - 1) * sizeof(Row));
                        c->n--;
                        c->saved--;
                        if (!save_rows(c)) {
                            load_rows(c);
                            gui_message("Zorro - Connect to Server", "The list could not be saved.");
                        }
                        fill(c, sel < c->saved ? sel : c->saved - 1);
                    }
                    break;
                case G_CANCEL:
                    done = TRUE;
                    break;
                }
            }
        }
        gui_busy(FALSE);
        gui_wait_done();
    }
    if (ok) {
        if (!tidy(url, last, sizeof(last)))
            strcpy(last, "ftp://");
    }
    if (c->wo)
        DisposeObject(c->wo);
    FreeListBrowserList(&c->l);
    free_rows(c);
    FreeVec(c->row);
    FreeVec(c);
    return ok && url[0];
}
