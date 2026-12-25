/*
 * zweb [ADDRESS...] [BROWSER program]
 *
 * Web pages in the browser: addresses, HTML files and .url files (Internet
 * shortcuts). With Tachyon running they open there, in a new tab; if not,
 * it is started. No ADDRESS: the browser comes to the front.
 *
 * It also starts from icons, as the default tool of HTML files: a double
 * click in Zorro or in Workbench then opens the page in the browser.
 *
 * Which browser: BROWSER, or the file ENV:Zorro/Browser (one line, its full
 * path), or Tachyon where it usually is. Without any, addresses go to
 * C:OpenURL and files to MultiView.
 */
#include <dos/dostags.h>
#include <intuition/intuitionbase.h>
#include <workbench/startup.h>
#include <proto/intuition.h>
#include "zcmd.h"

static const char ver[] __attribute__((used)) = "$VER: zweb 1.0 (25.12.2026)";

#define PORT  "TACHYON"
#define START "ZWEB.STARTING"           /* while one zweb waits for the browser to come up */

struct IntuitionBase *IntuitionBase;

static BOOL there(const char *port)
{
    BOOL y;
    Forbid();
    y = FindPort((STRPTR)port) != NULL;
    Permit();
    return y;
}

static BOOL is_file(const char *path)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (l)
        UnLock(l);
    return l != 0;
}

/* no "please insert volume" for an assign that is not there */
static BOOL find_browser(const char *given, char *out, ULONG len)
{
    static const char *usual[] = { "Tachyon:Tachyon", "SYS:Internet/Tachyon/Tachyon",
        "SYS:Programs/Tachyon/Tachyon", "SYS:Tachyon/Tachyon", "Work:Internet/Tachyon/Tachyon", "Work:Tachyon/Tachyon", NULL };
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR win = me->pr_WindowPtr;
    BOOL ok = FALSE;
    int i;

    me->pr_WindowPtr = (APTR)-1;
    if (given)
        ok = full_path(given, out, len);
    else {
        LONG n = GetVar((STRPTR)"Zorro/Browser", (STRPTR)out, len, 0);
        while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == ' '))
            out[--n] = 0;
        ok = n > 0 && is_file(out);
        for (i = 0; !ok && usual[i]; i++)
            if (is_file(usual[i])) {
                snprintf(out, len, "%s", usual[i]);
                ok = TRUE;
            }
    }
    me->pr_WindowPtr = win;
    return ok;
}

static BOOL shell(const char *cmd, const char *drawer)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)"NIL:", MODE_NEWFILE), dir = 0, old = 0;
    BOOL ok;
    if (drawer && (dir = Lock((STRPTR)drawer, SHARED_LOCK)))
        old = CurrentDir(dir);
    ok = in && out && SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, SYS_Asynch, TRUE,
                                 NP_StackSize, 200000, TAG_DONE) != -1;
    if (dir) {
        CurrentDir(old);
        UnLock(dir);
    }
    if (!ok) {
        if (in) Close(in);
        if (out) Close(out);
    }
    return ok;
}

/* its window (the one it used last is the first one found) and its screen, to the front */
static void to_front(void)
{
    struct MsgPort *port;
    struct Task *task = NULL;
    struct Screen *s;
    struct Window *w;
    ULONG lock;

    if (!IntuitionBase && !(IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39)))
        return;
    Forbid();
    if ((port = FindPort((STRPTR)PORT)))
        task = port->mp_SigTask;
    Permit();
    if (!task)
        return;
    lock = LockIBase(0);
    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
        for (w = s->FirstWindow; w; w = w->NextWindow)
            if (w->UserPort && w->UserPort->mp_SigTask == task && w->Title && !(w->Flags & WFLG_BACKDROP))
                goto found;
    w = NULL;
found:
    UnlockIBase(lock);
    if (w) {
        ScreenToFront(s);
        WindowToFront(w);
        ActivateWindow(w);
    }
}

/* the address inside an Internet shortcut */
static BOOL shortcut(const char *path, char *out, ULONG len)
{
    static char l[1024];
    ULONG n = strlen(path);
    BOOL ok = FALSE;
    BPTR f;
    if (n < 5 || strcasecmp(path + n - 4, ".url") || !(f = Open((STRPTR)path, MODE_OLDFILE)))
        return FALSE;
    while (!ok && FGets(f, (STRPTR)l, sizeof(l)))
        if (!strncasecmp(l, "URL=", 4)) {
            l[strcspn(l, "\r\n")] = 0;
            snprintf(out, len, "%s", l + 4);
            ok = out[0] != 0;
        }
    Close(f);
    return ok;
}

/* a quotation mark would end the command's text: as in any address */
static void no_quotes(char *out, ULONG len, const char *s)
{
    ULONG o = 0;
    for (; *s && o + 4 < len; s++)
        if (*s == '"') {
            memcpy(out + o, "%22", 3);
            o += 3;
        } else
            out[o++] = *s;
    out[o] = 0;
}

static LONG web(const char *arg, const char *browser)
{
    static char path[1024], url[1024], cmd[2200], q[2100], prog[ZC_PATH], drawer[ZC_PATH];
    struct MsgPort *mark = NULL;
    BOOL file = FALSE, mine = FALSE;
    LONG rc = RETURN_WARN;
    int i;

    url[0] = 0;
    if (arg) {
        struct Process *me = (struct Process *)FindTask(NULL);
        APTR win = me->pr_WindowPtr;
        me->pr_WindowPtr = (APTR)-1;    /* http: is no volume to ask for */
        if (!strstr(arg, "://") && strncasecmp(arg, "about:", 6) && full_path(arg, path, sizeof(path))) {
            file = TRUE;
            if (shortcut(path, url, sizeof(url)))
                file = FALSE;
            else
                snprintf(url, sizeof(url), "%s", path);
        } else
            no_quotes(url, sizeof(url), arg);
        me->pr_WindowPtr = win;
    }

    /* only one zweb at a time starts the browser: the others wait for it to come up */
    if (!browser && (mark = CreateMsgPort())) {
        mark->mp_Node.ln_Name = (char *)START;
        for (i = 0; i < 200; i++) {
            Forbid();
            if (!FindPort((STRPTR)START)) {
                if (!FindPort((STRPTR)PORT)) {
                    AddPort(mark);
                    mine = TRUE;
                }
                i = 200;
            }
            Permit();
            if (i < 200)
                Delay(10);
        }
    }
    if (!mine && !browser && there(PORT)) {
        rc = 0;
        if (url[0]) {
            snprintf(cmd, sizeof(cmd), "OPEN \"%s\"", url);
            rc = rexx_to(PORT, cmd, NULL, 0);
        }
        if (rc == 0) {
            to_front();
            goto out;
        }
        if (rc > 0) {
            rc = RETURN_ERROR;
            goto out;
        }
        rc = RETURN_WARN;               /* it has just closed: start it */
    }
    if (find_browser(browser, prog, sizeof(prog))) {
        snprintf(drawer, sizeof(drawer), "%s", prog);
        *PathPart((STRPTR)drawer) = 0;
        quoted(cmd, sizeof(cmd), prog);
        if (url[0]) {
            quoted(q, sizeof(q), url);
            snprintf(cmd + strlen(cmd), sizeof(cmd) - strlen(cmd), " %s", q);
        }
        rc = shell(cmd, drawer) ? 0 : RETURN_ERROR;
        if (rc == 0 && !strcasecmp((char *)FilePart((STRPTR)prog), "Tachyon"))
            for (i = 0; i < 100 && !there(PORT) && !ctrl_c(); i++)
                Delay(10);
        goto out;
    }
    if (!url[0])
        goto out;
    quoted(q, sizeof(q), url);
    if (file)
        snprintf(cmd, sizeof(cmd), "SYS:Utilities/MultiView %s", q);
    else if (is_file("C:OpenURL"))
        snprintf(cmd, sizeof(cmd), "C:OpenURL %s", q);
    else
        goto out;
    rc = shell(cmd, NULL) ? 0 : RETURN_ERROR;
out:
    if (mine)
        RemPort(mark);
    if (mark)
        DeleteMsgPort(mark);
    return rc;
}

static LONG one(const char *arg, const char *browser)
{
    LONG rc = web(arg, browser);
    if (rc)
        say_err("zweb", rc == RETURN_WARN ? "no browser found (put its path in ENVARC:Zorro/Browser)" : "could not open", arg);
    return rc;
}

int main(int argc, char **argv)
{
    static char path[ZC_PATH];
    LONG rc = 0, r;

    if (!argc) {                        /* from an icon: its files, as the default tool */
        struct WBStartup *wb = (struct WBStartup *)argv;
        LONG i;
        if (wb->sm_NumArgs < 2)
            web(NULL, NULL);
        for (i = 1; i < wb->sm_NumArgs; i++)
            if (wb->sm_ArgList[i].wa_Lock && NameFromLock(wb->sm_ArgList[i].wa_Lock, (STRPTR)path, sizeof(path))
                && AddPart((STRPTR)path, (STRPTR)wb->sm_ArgList[i].wa_Name, sizeof(path)))
                web(path, NULL);
    } else {
        LONG args[2] = { 0, 0 };
        struct RDArgs *rd = ReadArgs((STRPTR)"ADDRESS/M,BROWSER/K", args, NULL);
        STRPTR *a;
        if (!rd) {
            PrintFault(IoErr(), (STRPTR)"zweb");
            return RETURN_FAIL;
        }
        if (!(a = (STRPTR *)args[0]) || !*a)
            rc = one(NULL, (char *)args[1]);
        else
            for (; *a; a++)
                if ((r = one((char *)*a, (char *)args[1])) > rc)
                    rc = r;
        FreeArgs(rd);
    }
    if (IntuitionBase)
        CloseLibrary((struct Library *)IntuitionBase);
    zc_close();
    return rc;
}
