/*
 * programs.c - the Programs menu of the desktop: programs, folders and
 * commands of the user's choice, from the text file ENVARC:Zorro/Programs
 */
#include <exec/memory.h>
#include <dos/dostags.h>
#include <libraries/gadtools.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <proto/wb.h>
#include <stdio.h>
#include <string.h>
#include "zorro.h"

#define PR_FILE "ENVARC:Zorro/Programs"

static char *text;              /* the file, cut into strings */
static LONG textlen;
static struct { char *label, *cmd; } prog[PROGRAMS_MAX];    /* cmd NULL: a section, no label: a line */
static LONG nprog;
static struct DateStamp progdate;

static const char example[] =
"; Zorro: the Programs menu of the desktop.\n"
"; Edit with Desktop > Edit Programs Menu, or any text editor.\n"
";\n"
"; [Name]                   a sub-menu, with the lines up to the next one\n"
"; [-]                      the lines below are in the menu itself\n"
"; Menu text = command      -- on a line of its own: a separator\n"
";   WB program             a program, as if its icon were double-clicked\n"
";   OPEN folder            a window of Zorro\n"
";   anything else          runs like a Shell command\n"
"\n"
"[Tools]\n"
"Calculator = WB SYS:Tools/Calculator\n"
"Editor = WB SYS:Tools/TextEdit\n"
"MultiView = WB SYS:Utilities/MultiView\n"
"\n"
"[Settings]\n"
"Screen Mode = WB SYS:Prefs/ScreenMode\n"
"Fonts = WB SYS:Prefs/Font\n"
"--\n"
"All Settings = OPEN SYS:Prefs\n"
"\n"
"[-]\n"
"Shell = NewShell\n";

static char *trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
        *--e = 0;
    return s;
}

void programs_free(void)
{
    if (text) FreeVec(text);
    text = NULL;
    nprog = 0;
    textlen = 0;
    memset(&progdate, 0, sizeof(progdate));
}

/* the size and the date of the file; -1: there is none */
static LONG look(struct DateStamp *ds)
{
    struct FileInfoBlock *fib;
    BPTR l = Lock((STRPTR)PR_FILE, SHARED_LOCK);
    LONG size = -1;
    if (!l)
        return -1;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib) && fib->fib_DirEntryType < 0 && fib->fib_Size < 65536) {
            size = fib->fib_Size;
            *ds = fib->fib_Date;
        }
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(l);
    return size;
}

/* is the file another one than the menu was made from? */
BOOL programs_changed(void)
{
    struct DateStamp ds;
    LONG n = look(&ds);
    return n < 0 ? text != NULL : !text || n != textlen || CompareDates(&ds, &progdate) != 0;
}

/* read it again: only while no menu points at the texts. How many lines */
LONG programs_load(void)
{
    BPTR fh;
    char *s, *next;

    if (!programs_changed())
        return nprog;
    programs_free();
    if ((textlen = look(&progdate)) < 0 || !(text = AllocVec(textlen + 1, MEMF_CLEAR))) {
        textlen = 0;
        return 0;
    }
    if ((fh = Open((STRPTR)PR_FILE, MODE_OLDFILE))) {
        LONG n = Read(fh, text, textlen);
        text[n > 0 ? n : 0] = 0;
        Close(fh);
    }
    for (s = text; s && nprog < PROGRAMS_MAX; s = next) {
        char *eq;
        if ((next = strchr(s, '\n')))
            *next++ = 0;
        s = trim(s);
        if (!*s || *s == ';')
            continue;
        prog[nprog].cmd = NULL;
        if (*s == '[') {
            if ((eq = strchr(s, ']')))
                *eq = 0;
            s = trim(s + 1);
            prog[nprog++].label = s;
        } else if (!strcmp(s, "--")) {
            prog[nprog].cmd = s;
            prog[nprog++].label = NULL;
        } else if ((eq = strchr(s, '='))) {
            *eq = 0;
            prog[nprog].label = trim(s);
            prog[nprog].cmd = trim(eq + 1);
            if (*prog[nprog].label && *prog[nprog].cmd)
                nprog++;
        }
    }
    return nprog;
}

/* the lines of the menu, one more than programs_load() said at most: ids from base on */
LONG programs_menu(struct NewMenu *nm, ULONG base)
{
    LONG i, n = 0, items = 0, subs = 0;
    BOOL sub = FALSE;
    if (!nprog)
        return 0;
    nm[n].nm_Type = NM_TITLE;
    nm[n++].nm_Label = (STRPTR)"Programs";
    for (i = 0; i < nprog; i++) {
        if (!prog[i].cmd) {
            sub = strcmp(prog[i].label, "-") != 0;
            /* a section with nothing in it is left out */
            if (!sub || !*prog[i].label || i + 1 >= nprog || !prog[i + 1].cmd)
                continue;
            /* Intuition can tell 63 items and 31 sub-items apart */
            if (items == 63)
                break;
            items++;
            subs = 0;
            nm[n].nm_Type = NM_ITEM;
            nm[n++].nm_Label = (STRPTR)prog[i].label;
            continue;
        }
        if (sub ? subs == 31 : items == 63)
            continue;
        if (sub)
            subs++;
        else
            items++;
        nm[n].nm_Type = sub ? NM_SUB : NM_ITEM;
        nm[n].nm_Label = prog[i].label ? (STRPTR)prog[i].label : NM_BARLABEL;
        nm[n++].nm_UserData = prog[i].label ? (APTR)(base + i) : NULL;
    }
    return n > 1 ? n : 0;
}

static BOOL is_drawer(const char *path)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    BOOL dir = l && fib && Examine(l, fib) && fib->fib_DirEntryType > 0;
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    return dir;
}

void programs_run(LONG i)
{
    char name[ZPATH_MAX], msg[ZPATH_MAX + 64];
    const char *c;
    BOOL ok;
    if (i < 0 || i >= nprog || !prog[i].cmd || !prog[i].label)
        return;
    c = prog[i].cmd;
    if (!Strnicmp((STRPTR)c, (STRPTR)"WB ", 3) || !Strnicmp((STRPTR)c, (STRPTR)"OPEN ", 5)) {
        BOOL wb = c[2] == ' ';
        char *q;
        c += wb ? 3 : 5;
        while (*c == ' ')
            c++;
        xstrlcpy(name, *c == '"' ? c + 1 : c, sizeof(name));
        if (*c == '"' && (q = strchr(name, '"')))
            *q = 0;
        if (is_drawer(name))            /* Workbench's own window would open behind the desktop */
            gui_show(name), ok = TRUE;
        else
            ok = wb && wb_open(name, NULL);
    } else {
        BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out, old = cd_sys();
        xstrlcpy(name, c, sizeof(name));
        snprintf(msg, sizeof(msg), "CON:40/40/640/200/Zorro: %.40s/AUTO/CLOSE/WAIT", prog[i].label);
        out = Open((STRPTR)msg, MODE_NEWFILE);
        ok = in && out && SystemTags((STRPTR)c, SYS_Input, (ULONG)in, SYS_Output, (ULONG)out, SYS_Asynch, TRUE,
                                     SYS_UserShell, TRUE, NP_StackSize, 32768, TAG_DONE) != -1;
        cd_back(old);
        if (!ok) {
            if (in) Close(in);
            if (out) Close(out);
        }
    }
    if (!ok) {
        snprintf(msg, sizeof(msg), "This could not be started:\n%s", name);
        gui_message("Programs", msg);
    }
}

void programs_edit(void)
{
    BPTR l = Lock((STRPTR)PR_FILE, SHARED_LOCK);
    if (l)
        UnLock(l);
    else {
        if ((l = CreateDir((STRPTR)"ENVARC:Zorro")))
            UnLock(l);
        safe_write(PR_FILE, example, sizeof(example) - 1);
    }
    text_edit(PR_FILE);
}
