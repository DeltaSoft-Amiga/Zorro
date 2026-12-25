/*
 * The z-commands: small Shell commands that work with Zorro (and some
 * without it). Each is one .c file that includes this one.
 *
 * Here: talking to Zorro's ARexx port, and full paths.
 */
#ifndef ZCMD_H
#define ZCMD_H

#include <exec/types.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <rexx/storage.h>
#include <rexx/errors.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/dosextens.h>
#include <proto/rexxsyslib.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define ZC_PATH 512

struct RxsLib *RexxSysBase;

/* Send one ARexx command to the program with that port. Returns the RC (-1:
 * it is not running, -2: no memory or no rexxsyslib); the result string, if
 * any, goes to res. */
static __attribute__((unused)) LONG rexx_to(const char *to, const char *cmd, char *res, ULONG rlen)
{
    struct MsgPort *reply, *port;
    struct RexxMsg *rm;
    LONG rc = -2;

    if (res && rlen)
        res[0] = 0;
    if (!RexxSysBase && !(RexxSysBase = (struct RxsLib *)OpenLibrary((STRPTR)"rexxsyslib.library", 36)))
        return -2;
    if (!(reply = CreateMsgPort()))
        return -2;
    if ((rm = CreateRexxMsg(reply, NULL, (STRPTR)to))) {
        rm->rm_Action = RXCOMM | RXFF_RESULT;
        if ((rm->rm_Args[0] = (STRPTR)CreateArgstring((STRPTR)cmd, strlen(cmd)))) {
            rc = -1;
            Forbid();
            if ((port = FindPort((STRPTR)to))) {
                PutMsg(port, (struct Message *)rm);
                rc = 0;
            }
            Permit();
            if (rc == 0) {
                WaitPort(reply);
                GetMsg(reply);
                rc = rm->rm_Result1;
                if (rc == 0 && rm->rm_Result2) {
                    if (res && rlen) {
                        strncpy(res, (char *)rm->rm_Result2, rlen - 1);
                        res[rlen - 1] = 0;
                    }
                    DeleteArgstring((UBYTE *)rm->rm_Result2);
                }
            }
            DeleteArgstring((UBYTE *)rm->rm_Args[0]);
        }
        DeleteRexxMsg(rm);
    }
    DeleteMsgPort(reply);
    return rc;
}

static __attribute__((unused)) LONG zrexx(const char *cmd, char *res, ULONG rlen)
{
    return rexx_to("ZORRO", cmd, res, rlen);
}

static __attribute__((unused)) void zc_close(void)
{
    if (RexxSysBase)
        CloseLibrary((struct Library *)RexxSysBase);
    RexxSysBase = NULL;
}

/* the full path of name, as the Shell's current folder sees it */
static __attribute__((unused)) BOOL full_path(const char *name, char *out, ULONG len)
{
    BPTR l = Lock((STRPTR)name, SHARED_LOCK);
    BOOL ok;
    if (!l)
        return FALSE;
    ok = NameFromLock(l, (STRPTR)out, len);
    UnLock(l);
    return ok;
}

static __attribute__((unused)) BOOL is_dir(const char *path)
{
    struct FileInfoBlock *fib;
    BPTR l;
    BOOL d = FALSE;
    if (!(l = Lock((STRPTR)path, SHARED_LOCK)))
        return FALSE;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib))
            d = fib->fib_DirEntryType > 0;
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(l);
    return d;
}

/* "text" with the quotes ARexx and the Shell need: "a b" -> '"a b"' */
static __attribute__((unused)) void quoted(char *out, ULONG len, const char *s)
{
    ULONG o = 0;
    if (len < 3)
        return;
    out[o++] = '"';
    while (*s && o < len - 2) {
        if (*s == '"' || *s == '*') {   /* the Shell's escape */
            if (o >= len - 3)
                break;
            out[o++] = '*';
        }
        out[o++] = *s++;
    }
    out[o++] = '"';
    out[o] = 0;
}

/* messages go to the error stream, so that `backticks` get only results */
static __attribute__((unused)) void say_err(const char *cmd, const char *text, const char *arg)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    BPTR fh = me->pr_CES ? me->pr_CES : Output();
    FPuts(fh, (STRPTR)cmd);
    FPuts(fh, (STRPTR)": ");
    FPuts(fh, (STRPTR)text);
    if (arg) {
        FPuts(fh, (STRPTR)" ");
        FPuts(fh, (STRPTR)arg);
    }
    FPuts(fh, (STRPTR)"\n");
}

static __attribute__((unused)) BOOL ctrl_c(void)
{
    return (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) != 0;
}

/* sizes as people read them: 512 B, 12.3 KB, 1.2 MB */
static __attribute__((unused)) void human(char *out, ULONG len, ULONG hi, ULONG lo)
{
    /* hi:lo is a 64-bit byte count */
    static const char *u[] = { "B", "KB", "MB", "GB", "TB" };
    int i = 0;
    ULONG frac = 0;
    while ((hi || lo >= 1024) && i < 4) {
        frac = (lo & 1023) * 10 / 1024;
        lo = (lo >> 10) | (hi << 22);
        hi >>= 10;
        i++;
    }
    if (i == 0)
        snprintf(out, len, "%lu B", (unsigned long)lo);
    else if (lo < 100)
        snprintf(out, len, "%lu.%lu %s", (unsigned long)lo, (unsigned long)frac, u[i]);
    else
        snprintf(out, len, "%lu %s", (unsigned long)lo, u[i]);
}

#endif
