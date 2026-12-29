/* What ZorroDisk, ZorroHistory, ZorroShot and ZorroKeys share. Included once by each, after ZT_NAME, ZT_PORT */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/icclass.h>
#include <intuition/gadgetclass.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/string.h>
#include <gadgets/integer.h>
#include <gadgets/checkbox.h>
#include <gadgets/chooser.h>
#include <gadgets/listbrowser.h>
#include <images/label.h>
#include <libraries/asl.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/string.h>
#include <proto/integer.h>
#include <proto/checkbox.h>
#include <proto/chooser.h>
#include <proto/listbrowser.h>
#include <proto/label.h>
#include <proto/asl.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include "../zcmd/zcmd.h"

/* a stack of our own, as in ZorroNet */
extern void __stkinit(void);
void *__stkinit_ref = __stkinit;
unsigned long __stack = 65536;

static Object *win;
static struct Window *w;
static struct Requester lockreq;
static int locks;

static __attribute__((unused)) void lock_win(void)
{
    if (w && !locks++) {
        InitRequester(&lockreq);
        Request(&lockreq, w);
        SetWindowPointer(w, WA_BusyPointer, TRUE, TAG_DONE);
    }
}

static __attribute__((unused)) void unlock_win(void)
{
    if (w && locks && !--locks) {
        EndRequest(&lockreq, w);
        SetWindowPointer(w, WA_BusyPointer, FALSE, TAG_DONE);
    }
}

static LONG easy(const char *buttons, const char *text)
{
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)ZT_NAME, (STRPTR)"%s", (STRPTR)buttons };
    LONG r;
    lock_win();
    r = EasyRequest(w, &es, NULL, (ULONG)text);
    unlock_win();
    return r;
}
static __attribute__((unused)) void request(const char *text) { easy("OK", text); }
static __attribute__((unused)) BOOL ask(const char *text, const char *buttons) { return easy(buttons, text) == 1; }

/* One of each program: a second start signals the first (Ctrl+F: come to the front) */
static struct MsgPort *myport;
static BOOL first_one(void)
{
    struct MsgPort *other;
    if (!(myport = CreateMsgPort()))
        return FALSE;
    myport->mp_Node.ln_Name = (char *)ZT_PORT;
    Forbid();
    if ((other = FindPort((STRPTR)ZT_PORT)))
        Signal(other->mp_SigTask, SIGBREAKF_CTRL_F);
    else
        AddPort(myport);
    Permit();
    if (other) {
        DeleteMsgPort(myport);
        myport = NULL;
    }
    return !other;
}

static void drop_port(void)
{
    if (myport) {
        RemPort(myport);
        DeleteMsgPort(myport);
        myport = NULL;
    }
}

/* one line of a settings file: its value, or NULL */
static __attribute__((unused)) const char *value_of(const char *line, const char *key)
{
    ULONG n = strlen(key);
    return !Strnicmp((STRPTR)line, (STRPTR)key, n) && line[n] == '=' ? line + n + 1 : NULL;
}

/* ENV:Zorro/<name> and ENVARC:Zorro/<name> */
static __attribute__((unused)) BOOL save_text(const char *name, const char *text)
{
    static const char *const dirs[] = { "ENV:Zorro", "ENVARC:Zorro" };
    char p[80];
    BOOL ok = TRUE;
    int i;
    for (i = 0; i < 2; i++) {
        BPTR f = Lock((STRPTR)dirs[i], SHARED_LOCK);
        if (!f)
            f = CreateDir((STRPTR)dirs[i]);
        if (f)
            UnLock(f);
        snprintf(p, sizeof(p), "%s/%s", dirs[i], name);
        if (!(f = Open((STRPTR)p, MODE_NEWFILE))) {
            ok = FALSE;
            continue;
        }
        if (Write(f, (APTR)text, strlen(text)) != (LONG)strlen(text))
            ok = FALSE;
        if (!Close(f))
            ok = FALSE;
    }
    return ok;
}

/* a file or a drawer picked by the user, over what is in path now */
static __attribute__((unused)) BOOL pick_path(char *path, ULONG len, const char *title, BOOL drawer, BOOL save)
{
    struct FileRequester *fr;
    char dir[ZC_PATH], file[110];
    BOOL ok = FALSE;
    file[0] = 0;
    strncpy(dir, path, sizeof(dir) - 1);
    dir[sizeof(dir) - 1] = 0;
    if (!drawer) {
        strncpy(file, (char *)FilePart((STRPTR)dir), sizeof(file) - 1);
        file[sizeof(file) - 1] = 0;
        *PathPart((STRPTR)dir) = 0;
    }
    lock_win();
    if ((fr = AllocAslRequestTags(ASL_FileRequest, ASLFR_Window, (ULONG)w, ASLFR_TitleText, (ULONG)title,
                                  ASLFR_InitialDrawer, (ULONG)dir, ASLFR_InitialFile, (ULONG)file,
                                  ASLFR_DrawersOnly, drawer, ASLFR_DoSaveMode, save, ASLFR_RejectIcons, TRUE, TAG_DONE))) {
        if (AslRequest(fr, NULL) && strlen((char *)fr->fr_Drawer) < len) {
            strcpy(path, (char *)fr->fr_Drawer);
            ok = drawer || (fr->fr_File[0] && AddPart((STRPTR)path, fr->fr_File, len));
        }
        FreeAslRequest(fr);
    }
    unlock_win();
    return ok;
}

/* a drawer shown by Zorro, or by the Workbench command of the system */
static __attribute__((unused)) void show_drawer(const char *path)
{
    static char cmd[ZC_PATH + 20], q[ZC_PATH + 8];
    BPTR nil;
    quoted(q, sizeof(q), path);
    snprintf(cmd, sizeof(cmd), "C:zopen %s", q);
    if ((nil = Open((STRPTR)"NIL:", MODE_NEWFILE)) &&
        SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, 0, SYS_Asynch, TRUE, TAG_DONE) == -1)
        Close(nil);
}

/* Zorro starts a tool that has a file here, hidden (KEEP): src/main.c */
static __attribute__((unused)) BOOL autostart(void)
{
    BPTR l = Lock((STRPTR)"ENV:Zorro/Start-" ZT_NAME, SHARED_LOCK);
    if (l)
        UnLock(l);
    return l != 0;
}

static __attribute__((unused)) void set_autostart(BOOL on)
{
    if (on)
        save_text("Start-" ZT_NAME, "Zorro starts " ZT_NAME "\n");
    else {
        DeleteFile((STRPTR)"ENV:Zorro/Start-" ZT_NAME);
        DeleteFile((STRPTR)"ENVARC:Zorro/Start-" ZT_NAME);
    }
}

/* the arguments of the tools that stay: KEEP (start hidden; one that runs stays as it is), QUIT. TRUE: go on */
static __attribute__((unused)) BOOL resident_start(int argc, char **argv, BOOL *hidden)
{
    BOOL quit = argc > 1 && !Stricmp((STRPTR)argv[1], (STRPTR)"QUIT");
    *hidden = argc > 1 && !Stricmp((STRPTR)argv[1], (STRPTR)"KEEP");
    if (quit || *hidden) {
        struct MsgPort *p;
        Forbid();
        if ((p = FindPort((STRPTR)ZT_PORT)) && quit)
            Signal(p->mp_SigTask, SIGBREAKF_CTRL_C);
        Permit();
        if (p || quit)
            return FALSE;
    }
    return first_one();
}
