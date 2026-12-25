/*
 * Zorro - Open With, and your own items in the right-click menus.
 *
 * The rules are a text file, ENVARC:Zorro/OpenWith:
 *
 *   [type:Image]                        what the items are for
 *   View with MultiView = SYS:Utilities/MultiView %f
 *   [#?.(lha|lzx)]
 *   Test archive = C:LhA t %f
 *   [here]
 *   List the folder = C:List %p
 *
 * "Convert/To JPEG = ..." puts the item into the sub-menu Convert.
 *
 * A section is one of: all (anything selected), files, folders, here (the
 * menu of empty space in a folder), menu (the Commands menu of the menu
 * bar, whatever is selected), type:<Type> (as in the Type column)
 * or an AmigaDOS pattern for the name ("*" works as "#?"). An item shows
 * when everything selected matches its section.
 *
 * The command: %f the selected files and folders (full paths, quoted),
 * %n the name of the first one, %p the folder shown, %% a "%". Without
 * %f, %n or %p the files go at the end. A command that starts with "WB "
 * starts a Workbench program with the files as its arguments (like
 * dropping icons on it); a .rexx script or "rx" runs with SYS:Rexxc/rx,
 * other commands as in a Shell, in the folder shown. Output, if any,
 * goes to a window that waits to be closed.
 */
#include <exec/memory.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <libraries/asl.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/asl.h>
#include <proto/wb.h>
#include <datatypes/datatypes.h>
#include <proto/datatypes.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"

#define OW_FILE   "ENVARC:Zorro/OpenWith"
#define OW_RULES  64
#define OW_ARGS   16            /* files given to a program */
#define OW_CMDMAX 2048

enum { OS_ALL, OS_FILES, OS_FOLDERS, OS_HERE, OS_TYPE, OS_PATTERN, OS_MENU, OS_DATATYPE };

typedef struct {
    UBYTE sect;
    char  match[64];            /* type name, or parsed pattern */
    char  label[64];            /* "Sub-menu/Item", or just "Item" */
    char *cmd;
} Rule;

static Rule rules[OW_RULES];
static int nrules;
static struct DateStamp ruledate;
static LONG rulesize;
static BOOL loaded;
static int shown[OPENWITH_MAX];   /* rules in the menu, in order */
static int nshown;

static const char default_rules[] =
"; Zorro: Open With and your own right-click menu items.\n"
"; Edit with Project > Edit Open With Rules, or any text editor.\n"
";\n"
"; [section] says which items a group is for:\n"
";   [all] [files] [folders]   whatever is selected\n"
";   [here]                    the menu of empty space in a folder\n"
";   [menu]                    the Commands menu at the top of the screen\n"
";   [type:Image]              a type as in the Type column (Text, Image,\n"
";                             Audio, Video, Archive, Program, Script ...)\n"
";   [datatype:JPEG]           what the system's DataTypes say the file is:\n"
";                             a format (JPEG, ILBM, GIF ...) or a group\n"
";                             (Picture, Sound, Text, Document, Animation ...)\n"
";   [#?.(lha|lzx)]            an AmigaDOS pattern for the name\n"
"; then lines   Menu text = command   (Sub-menu/Text = command for a sub-menu)\n"
";   %f  the selected files (full paths, quoted)   %n  the first name\n"
";   %p  the folder shown                           %%  a percent sign\n"
"; \"WB program\" starts a Workbench program with the files, as if they\n"
"; were dropped on its icon. A .rexx script (or rx script) runs through\n"
"; ARexx, so it can talk back to Zorro at the port ZORRO. Anything else\n"
"; runs like a Shell command in the folder shown.\n"
"\n"
"[type:Image]\n"
"View with MultiView = WB SYS:Utilities/MultiView\n"
"\n"
"[type:Text]\n"
"Edit with TextEdit = WB SYS:Tools/TextEdit\n"
"Read with MultiView = WB SYS:Utilities/MultiView\n"
"\n"
"[type:Script]\n"
"Edit with TextEdit = WB SYS:Tools/TextEdit\n"
"\n"
"[#?.(htm|html|url)]\n"
"Open in Browser = C:zweb %f\n"
"\n"
"[type:Program]\n"
"Show Version = C:Version %f FULL\n"
"\n"
"[here]\n"
"List Folder = C:List %p\n"
"\n"
"[menu]\n"
"Free Space = C:Info\n"
"Show/Assigns = C:Assign\n"
"Show/Versions = C:Version FULL\n";

/* ------------------------------------------------------------------ */
/* the rules file                                                      */

static void free_rules(void)
{
    int i;
    for (i = 0; i < nrules; i++)
        if (rules[i].cmd)
            FreeVec(rules[i].cmd);
    nrules = 0;
}

void openwith_free(void)
{
    free_rules();
    loaded = FALSE;
}

static char *trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n' || e[-1] == '\r'))
        *--e = 0;
    return s;
}

static BOOL parse_section(const char *s, UBYTE *sect, char *match, ULONG mlen)
{
    match[0] = 0;
    if (!Stricmp((STRPTR)s, (STRPTR)"all"))     { *sect = OS_ALL; return TRUE; }
    if (!Stricmp((STRPTR)s, (STRPTR)"files"))   { *sect = OS_FILES; return TRUE; }
    if (!Stricmp((STRPTR)s, (STRPTR)"folders")) { *sect = OS_FOLDERS; return TRUE; }
    if (!Stricmp((STRPTR)s, (STRPTR)"here"))    { *sect = OS_HERE; return TRUE; }
    if (!Stricmp((STRPTR)s, (STRPTR)"menu"))    { *sect = OS_MENU; return TRUE; }
    if (!Strnicmp((STRPTR)s, (STRPTR)"type:", 5)) {
        *sect = OS_TYPE;
        xstrlcpy(match, trim((char *)s + 5), mlen);
        return match[0] != 0;
    }
    if (!Strnicmp((STRPTR)s, (STRPTR)"datatype:", 9)) {
        *sect = OS_DATATYPE;
        xstrlcpy(match, trim((char *)s + 9), mlen);
        return match[0] != 0;
    }
    {
        /* a pattern; "*" as "#?" */
        char tmp[80];
        ULONG n = 0;
        for (; *s && n < sizeof(tmp) - 3; s++) {
            if (*s == '*') { tmp[n++] = '#'; tmp[n++] = '?'; }
            else tmp[n++] = *s;
        }
        tmp[n] = 0;
        *sect = OS_PATTERN;
        return ParsePatternNoCase((STRPTR)tmp, (STRPTR)match, mlen) >= 0;
    }
}

static void write_default(void)
{
    BPTR l;
    if ((l = CreateDir((STRPTR)"ENVARC:Zorro")))
        UnLock(l);
    safe_write(OW_FILE, default_rules, sizeof(default_rules) - 1);
}

static BOOL file_date(struct DateStamp *ds, LONG *size)
{
    BPTR l = Lock((STRPTR)OW_FILE, SHARED_LOCK);
    struct FileInfoBlock *fib;
    BOOL ok = FALSE;
    if (!l)
        return FALSE;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib)) {
            *ds = fib->fib_Date;
            *size = fib->fib_Size;
            ok = TRUE;
        }
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(l);
    return ok;
}

/* (re)read the rules when the file is new or changed */
static void load_rules(void)
{
    struct DateStamp ds;
    LONG size = 0;
    BPTR fh;
    char line[OW_CMDMAX / 4];
    UBYTE sect = OS_ALL;
    char match[64] = "";
    BOOL insect = FALSE;

    if (!file_date(&ds, &size)) {
        if (loaded)
            return;                     /* gone: keep what we have */
        write_default();
        if (!file_date(&ds, &size))
            return;
    }
    /* the date, and the size: a date can stay the same (copies, emulators) */
    if (loaded && !CompareDates(&ds, &ruledate) && size == rulesize)
        return;
    free_rules();
    loaded = TRUE;
    ruledate = ds;
    rulesize = size;
    if (!(fh = Open((STRPTR)OW_FILE, MODE_OLDFILE)))
        return;
    while (FGets(fh, (STRPTR)line, sizeof(line)) && nrules < OW_RULES) {
        char *s = trim(line), *eq;
        if (!*s || *s == ';')
            continue;
        if (*s == '[') {
            char *e = strrchr(s, ']');
            if (e) *e = 0;
            insect = parse_section(trim(s + 1), &sect, match, sizeof(match));
            continue;
        }
        if (*s == '#' || !insect || !(eq = strchr(s, '=')))
            continue;
        *eq = 0;
        {
            Rule *r = &rules[nrules];
            char *lab = trim(s), *cmd = trim(eq + 1);
            if (!*lab || !*cmd)
                continue;
            r->sect = sect;
            xstrlcpy(r->match, match, sizeof(r->match));
            xstrlcpy(r->label, lab, sizeof(r->label));
            if (!(r->cmd = AllocVec(strlen(cmd) + 1, MEMF_ANY)))
                break;
            strcpy(r->cmd, cmd);
            nrules++;
        }
    }
    Close(fh);
}

/* ------------------------------------------------------------------ */
/* matching                                                            */

static BOOL is_dir(ZEntry *e)
{
    return e->dtype > 0 || e->kind == KIND_DIR || e->kind == KIND_LINKDIR || e->kind == KIND_VOLUME;
}

/* what DataTypes say about a file: asked once per menu, and only when a
 * rule needs it, for the system reads the file for this */
typedef struct {
    BOOL  asked;
    ULONG group;
    char  name[32], base[32];   /* "JPEG", "jpeg" */
} DtInfo;

static void dt_ask(Pane *p, ZEntry *e, DtInfo *d)
{
    char full[ZPATH_MAX];
    struct DataType *dt;
    BPTR lock;
    d->asked = TRUE;
    if (is_dir(e))
        return;
    pane_entry_path(p, e, full, sizeof(full));
    if (!(lock = Lock((STRPTR)full, SHARED_LOCK)))
        return;
    if ((dt = ObtainDataType(DTST_FILE, (APTR)lock, TAG_DONE))) {
        d->group = dt->dtn_Header->dth_GroupID;
        xstrlcpy(d->name, (char *)dt->dtn_Header->dth_Name, sizeof(d->name));
        xstrlcpy(d->base, (char *)dt->dtn_Header->dth_BaseName, sizeof(d->base));
        ReleaseDataType(dt);
    }
    UnLock(lock);
}

static BOOL dt_matches(const char *m, const DtInfo *d)
{
    static const struct { ULONG id; const char *name; } groups[] = {
        { GID_SYSTEM, "System" }, { GID_TEXT, "Text" }, { GID_DOCUMENT, "Document" },
        { GID_SOUND, "Sound" }, { GID_INSTRUMENT, "Instrument" }, { GID_MUSIC, "Music" },
        { GID_PICTURE, "Picture" }, { GID_ANIMATION, "Animation" }, { GID_MOVIE, "Movie" },
    };
    ULONG i;
    if (!d->group)
        return FALSE;
    if (!Stricmp((STRPTR)m, (STRPTR)d->name) || !Stricmp((STRPTR)m, (STRPTR)d->base))
        return TRUE;
    for (i = 0; i < sizeof(groups) / sizeof(groups[0]); i++)
        if (groups[i].id == d->group)
            return !Stricmp((STRPTR)m, (STRPTR)groups[i].name);
    return FALSE;
}

static BOOL rule_matches(Pane *p, Rule *r, ZEntry *e, DtInfo *d)
{
    switch (r->sect) {
    case OS_ALL:     return TRUE;
    case OS_FILES:   return !is_dir(e);
    case OS_FOLDERS: return is_dir(e);
    case OS_TYPE:    return !Stricmp((STRPTR)kind_name(e->kind), (STRPTR)r->match);
    case OS_DATATYPE:
        if (!d->asked)
            dt_ask(p, e, d);
        return dt_matches(r->match, d);
    case OS_PATTERN: return MatchPatternNoCase((STRPTR)r->match, (STRPTR)path_file(e->name)) != 0;
    }
    return FALSE;
}

/* files with full paths: not on servers or inside archives */
static BOOL usable(Pane *p)
{
    return !p->rem && !p->arc && p->virt != VIRT_DEVICES && !search_foreign(p);
}

int openwith_items(Pane *p, BOOL here, const char **labels, int max)
{
    ZEntry *v[OW_ARGS];
    DtInfo dt[OW_ARGS];
    ULONG n = 0, i;
    int k;

    memset(dt, 0, sizeof(dt));
    nshown = 0;
    if (!usable(p) || (here && p->virt))
        return 0;
    load_rules();
    if (!here && !(n = pane_selected_entries(p, v, OW_ARGS)))
        return 0;
    for (k = 0; k < nrules && nshown < max && nshown < OPENWITH_MAX; k++) {
        Rule *r = &rules[k];
        BOOL ok;
        if (here)
            ok = r->sect == OS_HERE;
        else {
            ok = r->sect != OS_HERE && r->sect != OS_MENU;
            for (i = 0; ok && i < n; i++)
                ok = rule_matches(p, r, v[i], &dt[i]);
        }
        if (ok) {
            labels[nshown] = r->label;
            shown[nshown++] = k;
        }
    }
    return nshown;
}

/* ------------------------------------------------------------------ */
/* running                                                             */

/* append s to the command, TRUE if it fits */
static BOOL put(char *out, ULONG *len, const char *s)
{
    ULONG l = strlen(s);
    if (*len + l + 1 > OW_CMDMAX) {
        *len = OW_CMDMAX;               /* nor will anything after it */
        return FALSE;
    }
    memcpy(out + *len, s, l + 1);
    *len += l;
    return TRUE;
}

/* in quotes, with the characters that mean something there marked */
static void put_quoted(char *out, ULONG *len, const char *s)
{
    char c[3] = { '*', 0, 0 };
    put(out, len, "\"");
    for (; *s; s++) {
        c[1] = *s;
        put(out, len, *s == '"' || *s == '*' ? c : c + 1);
    }
    put(out, len, "\"");
}

static void put_files(Pane *p, char *out, ULONG *len, ZEntry **v, ULONG n)
{
    ULONG i;
    char full[ZPATH_MAX];
    for (i = 0; i < n; i++) {
        pane_entry_path(p, v[i], full, sizeof(full));
        if (i) put(out, len, " ");
        put_quoted(out, len, full);
    }
}

/* the words of the command: %f %n %p filled in */
static BOOL expand(Pane *p, const char *cmd, ZEntry **v, ULONG n, char *out)
{
    ULONG len = 0;
    BOOL used = FALSE;
    char one[2] = { 0, 0 };
    out[0] = 0;
    for (; *cmd; cmd++) {
        if (*cmd == '%' && cmd[1]) {
            cmd++;
            if (*cmd == 'f') { put_files(p, out, &len, v, n); used = TRUE; continue; }
            if (*cmd == 'n') {
                if (n) put_quoted(out, &len, path_file(v[0]->name));
                used = TRUE;
                continue;
            }
            if (*cmd == 'p') {
                put_quoted(out, &len, p->path);
                used = TRUE;
                continue;
            }
        }
        one[0] = *cmd;
        if (!put(out, &len, one))
            return FALSE;
    }
    if (!used && n) {
        put(out, &len, " ");
        put_files(p, out, &len, v, n);
    }
    return len < OW_CMDMAX;         /* never with some of the files only */
}

/* start a Workbench program with files as its arguments */
static BOOL wb_start(Pane *p, const char *prog, ZEntry **v, ULONG n)
{
    struct TagItem tags[OW_ARGS * 2 + 1];
    BPTR locks[OW_ARGS];
    char full[ZPATH_MAX];
    ULONG i, k = 0;
    BOOL ok;
    for (i = 0; i < n && i < OW_ARGS; i++) {
        pane_entry_path(p, v[i], full, sizeof(full));
        if (!path_parent(full) || !(locks[k] = Lock((STRPTR)full, SHARED_LOCK)))
            continue;
        tags[k * 2].ti_Tag = WBOPENA_ArgLock;
        tags[k * 2].ti_Data = (ULONG)locks[k];
        tags[k * 2 + 1].ti_Tag = WBOPENA_ArgName;
        tags[k * 2 + 1].ti_Data = (ULONG)path_file(v[i]->target ? v[i]->target : v[i]->name);
        k++;
    }
    tags[k * 2].ti_Tag = TAG_DONE;
    ok = wb_open(prog, tags);
    for (i = 0; i < k; i++)
        UnLock(locks[i]);
    return ok;
}

/* run a command as from a Shell, in the pane's folder */
static BOOL cli_start(Pane *p, const char *cmd, const char *title)
{
    char con[96];
    BPTR in, out, dir = 0, old = 0;
    LONG r;
    snprintf(con, sizeof(con), "CON:40/40/640/200/Zorro: %.40s/AUTO/CLOSE/WAIT", title);
    if (!(in = Open((STRPTR)"NIL:", MODE_OLDFILE)))
        return FALSE;
    if (!(out = Open((STRPTR)con, MODE_NEWFILE))) {
        Close(in);
        return FALSE;
    }
    if (!p->virt && (dir = Lock((STRPTR)p->path, SHARED_LOCK)))
        old = CurrentDir(dir);
    r = SystemTags((STRPTR)cmd,
                   SYS_Input, (ULONG)in, SYS_Output, (ULONG)out,
                   SYS_Asynch, TRUE, SYS_UserShell, TRUE,
                   NP_StackSize, 32768, TAG_DONE);
    if (dir) {
        CurrentDir(old);
        UnLock(dir);
    }
    if (r == -1) {
        Close(in);
        Close(out);
        return FALSE;
    }
    return TRUE;
}

static BOOL ends_with(const char *s, ULONG l, const char *suffix)
{
    ULONG k = strlen(suffix);
    return l >= k && !Strnicmp((STRPTR)s + l - k, (STRPTR)suffix, k);
}

static BOOL run_rule(Pane *p, Rule *r, BOOL here)
{
    ZEntry *v[OW_ARGS];
    ULONG n = here ? 0 : pane_selected_entries(p, v, OW_ARGS);
    const char *c = r->cmd;
    char *buf;
    BOOL ok;

    if (!Strnicmp((STRPTR)c, (STRPTR)"WB ", 3)) {
        char prog[ZPATH_MAX];
        c += 3;
        while (*c == ' ') c++;
        xstrlcpy(prog, c, sizeof(prog));
        if (prog[0] == '"') {
            char *q = strchr(prog + 1, '"');
            if (q) *q = 0;
            memmove(prog, prog + 1, strlen(prog));
        }
        if (here) {
            /* the folder as the argument */
            BPTR l = Lock((STRPTR)p->path, SHARED_LOCK);
            struct TagItem t[3] = { { WBOPENA_ArgLock, (ULONG)l }, { WBOPENA_ArgName, (ULONG)"" }, { TAG_DONE, 0 } };
            ok = l && wb_open(prog, t);
            if (l) UnLock(l);
        } else
            ok = wb_start(p, prog, v, n);
        if (!ok) {
            char msg[ZPATH_MAX + 64];
            snprintf(msg, sizeof(msg), "Workbench could not start\n%s", prog);
            gui_message("Open With", msg);
        }
        return ok;
    }
    if (!(buf = AllocVec(OW_CMDMAX + 32, MEMF_ANY)))
        return FALSE;
    {
        /* ARexx: rx is in SYS:Rexxc, which programs started from
         * Workbench may not have in their path */
        const char *w = c;
        ULONG wl = 0;
        while (w[wl] && w[wl] != ' ')
            wl++;
        if (wl == 2 && !Strnicmp((STRPTR)w, (STRPTR)"rx", 2)) {
            strcpy(buf, "SYS:Rexxc/rx");
            ok = expand(p, c + 2, v, n, buf + strlen(buf));
        } else if (ends_with(w, wl, ".rexx") || ends_with(w, wl, ".rx")) {
            strcpy(buf, "SYS:Rexxc/rx ");
            ok = expand(p, c, v, n, buf + strlen(buf));
        } else
            ok = expand(p, c, v, n, buf);
    }
    if (!ok)
        gui_message("Open With", "Too many files for one command.");
    else if (!(ok = cli_start(p, buf, r->label)))
        gui_message("Open With", "The command could not be started.");
    FreeVec(buf);
    return ok;
}

/* the rules of the Commands menu: the label of the ith, NULL after the last.
 * i = 0 looks at the file again */
const char *openwith_menu(int i, int *rule)
{
    int k;
    if (i == 0)
        load_rules();
    for (k = 0; k < nrules; k++)
        if (rules[k].sect == OS_MENU && i-- == 0) {
            *rule = k;
            return rules[k].label;
        }
    return NULL;
}

/* did the rules change since the menus were made? */
BOOL openwith_changed(void)
{
    static struct DateStamp ds;
    static LONG size;
    load_rules();
    if (!CompareDates(&ds, &ruledate) && size == rulesize)
        return FALSE;
    ds = ruledate;
    size = rulesize;
    return TRUE;
}

/* one of them was picked: with what is selected, or just the folder */
BOOL openwith_menu_run(Pane *p, int rule)
{
    if (rule < 0 || rule >= nrules || rules[rule].sect != OS_MENU)
        return FALSE;
    if (!usable(p) || p->virt) {
        gui_flash("Open a drive or folder for this command");
        return FALSE;
    }
    return run_rule(p, &rules[rule], pane_selected_count(p) == 0);
}

BOOL openwith_run(Pane *p, int i, BOOL here)
{
    if (i < 0 || i >= nshown || shown[i] >= nrules)
        return FALSE;
    return run_rule(p, &rules[shown[i]], here);
}

/* ------------------------------------------------------------------ */
/* Open With...: pick a program                                        */

static char lastdrawer[ZPATH_MAX] = "SYS:Utilities";

/* the extension of name ("" if none), lower case */
static void extension(const char *name, char *ext, ULONG len)
{
    const char *d = strrchr(path_file(name), '.');
    ULONG i;
    ext[0] = 0;
    if (!d || !d[1] || strlen(d + 1) >= len)
        return;
    for (i = 0; d[1 + i]; i++)
        ext[i] = ToLower((UBYTE)d[1 + i]);
    ext[i] = 0;
}

static BOOL has_rule(const char *pattern_src, const char *prog)
{
    int k;
    char pat[64];
    UBYTE sect;
    if (!parse_section(pattern_src, &sect, pat, sizeof(pat)))
        return TRUE;
    for (k = 0; k < nrules; k++)
        if (rules[k].sect == OS_PATTERN && !strcmp(rules[k].match, pat) && strstr(rules[k].cmd, prog))
            return TRUE;
    return FALSE;
}

/* add "[#?.ext]  Open with Prog = WB prog" at the end of the rules */
static void remember(const char *ext, const char *prog)
{
    BPTR fh;
    char line[ZPATH_MAX + 96];
    if (!(fh = Open((STRPTR)OW_FILE, MODE_READWRITE)))
        return;
    Seek(fh, 0, OFFSET_END);
    snprintf(line, sizeof(line), "\n[#?.%s]\nOpen with %s = WB %s\n", ext, path_file(prog), prog);
    Write(fh, line, strlen(line));
    Close(fh);
}

BOOL openwith_pick(Pane *p)
{
    struct Library *AslBase;
    struct FileRequester *fr;
    ZEntry *v[OW_ARGS];
    ULONG n;
    char prog[ZPATH_MAX];
    BOOL ok = FALSE, picked = FALSE;

    if (!usable(p)) {
        gui_flash("Open With works on files on a disk");
        return FALSE;
    }
    if (!(n = pane_selected_entries(p, v, OW_ARGS))) {
        gui_flash("Nothing selected");
        return FALSE;
    }
    if (!(AslBase = OpenLibrary((STRPTR)"asl.library", 39)))
        return FALSE;
    if ((fr = AllocAslRequestTags(ASL_FileRequest,
                                  ASLFR_Screen, (ULONG)zscr,
                                  ASLFR_TitleText, (ULONG)"Open With: pick a program",
                                  ASLFR_InitialDrawer, (ULONG)lastdrawer,
                                  ASLFR_PositiveText, (ULONG)"Open",
                                  ASLFR_RejectIcons, TRUE,
                                  TAG_DONE))) {
        if (AslRequestTags(fr, ASLFR_Window, (ULONG)zwin, TAG_DONE) && fr->fr_File[0]) {
            xstrlcpy(lastdrawer, (char *)fr->fr_Drawer, sizeof(lastdrawer));
            xstrlcpy(prog, (char *)fr->fr_Drawer, sizeof(prog));
            AddPart((STRPTR)prog, fr->fr_File, sizeof(prog));
            picked = TRUE;
        }
        FreeAslRequest(fr);
    }
    CloseLibrary(AslBase);
    if (!picked)
        return FALSE;

    if (!(ok = wb_start(p, prog, v, n))) {
        char msg[ZPATH_MAX + 64];
        snprintf(msg, sizeof(msg), "Workbench could not start\n%s", prog);
        gui_message("Open With", msg);
        return FALSE;
    }

    /* offer it for files like this from now on */
    {
        char ext[16], sect[24];
        ULONG i;
        extension(v[0]->name, ext, sizeof(ext));
        for (i = 1; ext[0] && i < n; i++) {
            char e2[16];
            extension(v[i]->name, e2, sizeof(e2));
            if (strcmp(ext, e2))
                ext[0] = 0;
        }
        load_rules();
        snprintf(sect, sizeof(sect), "#?.%s", ext);
        if (ext[0] && !has_rule(sect, prog)) {
            struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Open With",
                                     (UBYTE *)"Offer %s in the menu\nof all .%s files?",
                                     (UBYTE *)"Add to Menu|Not Now" };
            if (gui_easy(zwin, &es, NULL, (ULONG)path_file(prog), (ULONG)ext) == 1) {
                remember(ext, prog);
                gui_flash("Added to ENVARC:Zorro/OpenWith");
            }
        }
    }
    return ok;
}

/* a text file in the editor the system has */
void text_edit(const char *file)
{
    static const char *const ed[] = { "SYS:Tools/TextEdit", "SYS:Tools/EditPad", "SYS:Tools/Editor", "C:Ed" };
    char cmd[ZPATH_MAX];
    BPTR l, in, out;
    int i;
    for (i = 0; i < 3; i++)
        if ((l = Lock((STRPTR)ed[i], SHARED_LOCK))) {
            UnLock(l);
            break;
        }
    snprintf(cmd, sizeof(cmd), "%s \"%s\"", ed[i], file);
    in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    out = Open((STRPTR)"NIL:", MODE_NEWFILE);
    if (SystemTags((STRPTR)cmd, SYS_Input, (ULONG)in, SYS_Output, (ULONG)out,
                   SYS_Asynch, TRUE, NP_StackSize, 32768, TAG_DONE) == -1) {
        if (in) Close(in);
        if (out) Close(out);
        snprintf(cmd, sizeof(cmd), "Could not start an editor for\n%s.", file);
        gui_message("Zorro", cmd);
    }
}

/* the rules file in an editor */
void openwith_edit(void)
{
    BPTR l;
    load_rules();
    if (!(l = Lock((STRPTR)OW_FILE, SHARED_LOCK)))
        write_default();
    else
        UnLock(l);
    text_edit(OW_FILE);
}
