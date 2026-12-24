/*
 * zopen [FILE...] [WITH program] [NEWTAB]
 *
 * Folders open in Zorro (in a new tab with NEWTAB; several folders, each
 * in a tab of its own); without Zorro, in a Workbench window. Files open
 * as a double click would open them, or with the program given by WITH.
 * No FILE: the Shell's current folder.
 */
#include <dos/dostags.h>
#include <proto/wb.h>
#include "zcmd.h"

static const char ver[] __attribute__((used)) = "$VER: zopen 1.0 (23.12.2026)";

struct Library *WorkbenchBase;

static BOOL wb_open(const char *path)
{
    BOOL ok = FALSE;
    if (!WorkbenchBase)
        WorkbenchBase = OpenLibrary((STRPTR)"workbench.library", 44);
    if (WorkbenchBase) {
        /* from its drawer and by its bare name, as Workbench does (wb_open in util.c) */
        static char up[ZC_PATH];
        STRPTR name = FilePart((STRPTR)path);
        BPTR dir = 0, old;
        if (*name && name != (STRPTR)path) {
            snprintf(up, sizeof(up), "%s", path);
            *PathPart((STRPTR)up) = 0;
            dir = Lock((STRPTR)up, SHARED_LOCK);
        }
        if (dir) {
            old = CurrentDir(dir);
            ok = OpenWorkbenchObject(name, TAG_DONE);
            UnLock(CurrentDir(old));
        }
        if (!ok)
            ok = OpenWorkbenchObject((STRPTR)path, TAG_DONE);
    }
    return ok;
}

static BOOL open_with(const char *prog, const char *path)
{
    static char cmd[ZC_PATH * 2 + 16], q[ZC_PATH + 8];
    BPTR in, out;
    quoted(q, sizeof(q), path);
    snprintf(cmd, sizeof(cmd), "%s %s", prog, q);
    in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    out = Open((STRPTR)"NIL:", MODE_NEWFILE);
    if (SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, SYS_Asynch, TRUE,
                   NP_StackSize, 32768, TAG_DONE) == -1) {
        Close(in);
        Close(out);
        return FALSE;
    }
    return TRUE;
}

static LONG open_dir(const char *path, BOOL newtab)
{
    static char cmd[ZC_PATH + 16], q[ZC_PATH + 8];
    LONG rc;
    quoted(q, sizeof(q), path);
    if (newtab && zrexx("CMD NEWTAB", NULL, 0) < 0)
        newtab = FALSE;
    snprintf(cmd, sizeof(cmd), "GO %s", q);
    rc = zrexx(cmd, NULL, 0);
    if (rc == 0)
        zrexx("ACTIVATE", NULL, 0);
    else if (rc < 0)                    /* no Zorro: Workbench */
        rc = wb_open(path) ? 0 : RETURN_ERROR;
    return rc;
}

/* an icon with no file of its name (games often have that) */
static BOOL icon_only(const char *name, char *path)
{
    static char info[ZC_PATH + 8];
    snprintf(info, sizeof(info), "%s.info", name);
    if (!full_path(info, path, ZC_PATH) || strlen(path) < 6)
        return FALSE;
    path[strlen(path) - 5] = 0;
    return TRUE;
}

int main(void)
{
    static char path[ZC_PATH];
    LONG args[3] = { 0, 0, 0 };
    struct RDArgs *rd = ReadArgs((STRPTR)"FILE/M,WITH/K,NEWTAB/S", args, NULL);
    STRPTR here[2] = { (STRPTR)"", NULL };
    STRPTR *files;
    LONG rc = RETURN_OK;

    if (!rd) {
        PrintFault(IoErr(), (STRPTR)"zopen");
        return RETURN_FAIL;
    }
    files = args[0] ? (STRPTR *)args[0] : here;
    for (; *files; files++) {
        static int dirs;                /* the second folder on: a tab of its own */
        LONG r;
        if (!full_path((char *)*files, path, sizeof(path)) && !icon_only((char *)*files, path)) {
            say_err("zopen", "not found:", (char *)*files);
            rc = RETURN_ERROR;
            continue;
        }
        if (args[1])
            r = open_with((char *)args[1], path) ? 0 : RETURN_ERROR;
        else if (is_dir(path))
            r = open_dir(path, args[2] != 0 || dirs++ > 0);
        else
            r = wb_open(path) ? 0 : RETURN_ERROR;
        if (r) {
            say_err("zopen", "could not open", path);
            rc = RETURN_ERROR;
        }
    }
    FreeArgs(rd);
    if (WorkbenchBase)
        CloseLibrary(WorkbenchBase);
    zc_close();
    return rc;
}
