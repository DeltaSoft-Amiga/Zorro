/*
 * vcon - can AmigaOS 3.2's own shell run in a terminal of ours?
 * Plays the console handler for a real shell started with System(): it
 * answers the DOS packets itself, "types" the lines of FILE and writes
 * all that comes out, and the packets, to stdout.
 *
 *   vcon FILE
 *
 * NOT WORKING YET (23.12.2026): it hangs before any output, cause unknown.
 * See docs/ZORRO-SHELL.md.
 */
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include <stdio.h>

static struct MsgPort *con;
static BPTR log_;
static int opens;

static void reply(struct DosPacket *p, LONG r1, LONG r2)
{
    struct MsgPort *to = p->dp_Port;
    p->dp_Port = con;
    p->dp_Res1 = r1;
    p->dp_Res2 = r2;
    PutMsg(to, p->dp_Link);
}

static void put(const char *s, LONG n)
{
    LONG i;
    for (i = 0; i < n; i++) {           /* readable escape sequences */
        UBYTE c = s[i];
        if (c == 27) FPuts(log_, (STRPTR)"<ESC>");
        else if (c == 0x9b) FPuts(log_, (STRPTR)"<CSI>");
        else if (c == 13) FPuts(log_, (STRPTR)"<CR>");
        else FPutC(log_, c);
    }
}

int main(int argc, char **argv)
{
    struct FileHandle *fh, *fo;
    BPTR in;
    BOOL run = TRUE;
    ULONG a0, a1;
    char line[256];
    log_ = Output();
    if (argc < 2 || !(in = Open((STRPTR)argv[1], MODE_OLDFILE)))
        return 20;
    con = CreateMsgPort();
    fh = AllocDosObject(DOS_FILEHANDLE, NULL);
    /* an output of its own: with SYS_Output NULL, System() opens "*" on our
     * port while we are still inside System() and cannot answer */
    fo = AllocDosObject(DOS_FILEHANDLE, NULL);
    if (!con || !fh || !fo)
        return 20;
    fh->fh_Type = con;
    fh->fh_Port = (struct MsgPort *)DOSTRUE;    /* interactive */
    fh->fh_Arg1 = 1;
    *fo = *fh;
    opens = 2;
    a0 = AvailMem(MEMF_ANY);
    if (SystemTags(NULL, SYS_Input, MKBADDR(fh), SYS_Output, MKBADDR(fo), SYS_Asynch, TRUE,
                   SYS_UserShell, TRUE, NP_ConsoleTask, (ULONG)con, TAG_DONE) == -1) {
        Printf((STRPTR)"System() failed\n");
        return 20;
    }
    a1 = AvailMem(MEMF_ANY);
    while (run) {
        struct Message *m;
        WaitPort(con);
        while ((m = GetMsg(con))) {
            struct DosPacket *p = (struct DosPacket *)m->mn_Node.ln_Name;
            switch (p->dp_Type) {
            case ACTION_WRITE:
                put((char *)p->dp_Arg2, p->dp_Arg3);
                Flush(log_);
                reply(p, p->dp_Arg3, 0);
                break;
            case ACTION_READ:
                if (FGets(in, (STRPTR)line, sizeof(line) - 1)) {
                    LONG n = strlen(line);
                    put("{type}", 6);
                    put(line, n);
                    if (n > p->dp_Arg3) n = p->dp_Arg3;
                    memcpy((void *)p->dp_Arg2, line, n);
                    reply(p, n, 0);
                } else {
                    put("{EOF}\n", 6);
                    reply(p, 0, 0);
                }
                break;
            case ACTION_FINDINPUT: case ACTION_FINDOUTPUT: case ACTION_FINDUPDATE: {
                struct FileHandle *f = BADDR(p->dp_Arg1);
                f->fh_Port = (struct MsgPort *)DOSTRUE;
                f->fh_Arg1 = 1;
                opens++;
                reply(p, DOSTRUE, 0);
                break;
            }
            case ACTION_END:
                reply(p, DOSTRUE, 0);
                if (--opens == 0)
                    run = FALSE;
                break;
            case ACTION_SCREEN_MODE:
                FPrintf(log_, (STRPTR)"{mode %ld}", p->dp_Arg1);
                reply(p, DOSTRUE, 0);
                break;
            case ACTION_WAIT_CHAR:
                reply(p, DOSFALSE, 0);
                break;
            case ACTION_CHANGE_SIGNAL:
                FPrintf(log_, (STRPTR)"{break port}");
                reply(p, DOSTRUE, 0);
                break;
            default:
                FPrintf(log_, (STRPTR)"{packet %ld?}", p->dp_Type);
                reply(p, DOSFALSE, ERROR_ACTION_NOT_KNOWN);
            }
        }
    }
    Close(in);
    FPrintf(log_, (STRPTR)"\nended by itself; the shell took %ld bytes at its start\n", a0 - a1);
    DeleteMsgPort(con);
    return 0;
}
