/*
 * zps [NAME pattern] [SORT NAME|PRI|STACK]
 *
 * Every Exec task and process, not only the Shells that Status shows:
 * priority, state, stack size and how much of it is in use now, the
 * Shell number and the command it runs.
 */
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <dos/dosextens.h>
#include <proto/utility.h>
#include "zcmd.h"

static const char ver[] __attribute__((used)) = "$VER: zps 1.0 (23.12.2026)";

#define MAXT 256

typedef struct {
    char  name[40], cmd[40];
    BYTE  pri;
    UBYTE state, type;
    ULONG stack, used;
    LONG  cli;
    APTR  addr;
} T;

static T t[MAXT];
static int nt;

static void bstr(BSTR b, char *out, int len)
{
    UBYTE *s = BADDR(b);
    int n = s ? s[0] : 0;
    if (n >= len)
        n = len - 1;
    if (n)
        memcpy(out, s + 1, n);
    out[n] = 0;
}

static void take(struct Task *tc, UBYTE state)
{
    T *e;
    if (nt >= MAXT)
        return;
    e = &t[nt++];
    e->addr = tc;
    strncpy(e->name, tc->tc_Node.ln_Name ? tc->tc_Node.ln_Name : "?", sizeof(e->name) - 1);
    e->name[sizeof(e->name) - 1] = 0;
    e->pri = tc->tc_Node.ln_Pri;
    e->state = state;
    e->type = tc->tc_Node.ln_Type;
    e->stack = (ULONG)tc->tc_SPUpper - (ULONG)tc->tc_SPLower;
    e->used = (ULONG)tc->tc_SPUpper - (ULONG)tc->tc_SPReg;
    e->cli = 0;
    e->cmd[0] = 0;
    if (e->type == NT_PROCESS) {
        struct Process *pr = (struct Process *)tc;
        struct CommandLineInterface *cli = BADDR(pr->pr_CLI);
        e->stack = pr->pr_StackSize > e->stack ? pr->pr_StackSize : e->stack;
        if (cli) {
            e->cli = pr->pr_TaskNum;
            if (cli->cli_Module)
                bstr(cli->cli_CommandName, e->cmd, sizeof(e->cmd));
        }
    }
    if (e->used > e->stack)
        e->used = 0;                    /* not on its own stack now */
}

static int sortkey;                     /* 0 pri, 1 name, 2 stack */

static int before(T *a, T *b)
{
    switch (sortkey) {
    case 1:  return Stricmp((STRPTR)a->name, (STRPTR)b->name) < 0;
    case 2:  return a->stack > b->stack;
    default: return a->pri > b->pri || (a->pri == b->pri && Stricmp((STRPTR)a->name, (STRPTR)b->name) < 0);
    }
}

struct Library *UtilityBase;

int main(void)
{
    static char pat[100], line[160];
    static const char *st[] = { "?", "added", "run", "ready", "wait", "except", "removed" };
    LONG args[2] = { 0, 0 };
    struct RDArgs *rd = ReadArgs((STRPTR)"NAME/K,SORT/K", args, NULL);
    struct Node *n;
    int i, j, shown = 0;

    if (!rd) {
        PrintFault(IoErr(), (STRPTR)"zps");
        return RETURN_FAIL;
    }
    UtilityBase = OpenLibrary((STRPTR)"utility.library", 37);
    if (args[1]) {
        if (!Stricmp((STRPTR)args[1], (STRPTR)"NAME")) sortkey = 1;
        else if (!Stricmp((STRPTR)args[1], (STRPTR)"STACK")) sortkey = 2;
        else if (Stricmp((STRPTR)args[1], (STRPTR)"PRI")) {
            say_err("zps", "SORT is NAME, PRI or STACK, not", (char *)args[1]);
            FreeArgs(rd);
            return RETURN_ERROR;
        }
    }
    if (args[0] && ParsePatternNoCase((STRPTR)args[0], (STRPTR)pat, sizeof(pat)) < 0) {
        say_err("zps", "bad pattern", (char *)args[0]);
        FreeArgs(rd);
        return RETURN_ERROR;
    }

    /* the lists change all the time: copy them quickly, print after */
    Disable();
    take(SysBase->ThisTask, TS_RUN);
    for (n = SysBase->TaskReady.lh_Head; n->ln_Succ; n = n->ln_Succ)
        take((struct Task *)n, TS_READY);
    for (n = SysBase->TaskWait.lh_Head; n->ln_Succ; n = n->ln_Succ)
        take((struct Task *)n, TS_WAIT);
    Enable();

    for (i = 1; i < nt; i++)
        for (j = i; j > 0 && before(&t[j], &t[j - 1]); j--) {
            T x = t[j];
            t[j] = t[j - 1];
            t[j - 1] = x;
        }

    FPuts(Output(), (STRPTR)" Pri State   Stack  Used  CLI  Type  Name\n");
    for (i = 0; i < nt; i++) {
        T *e = &t[i];
        if (args[0] && !MatchPatternNoCase((STRPTR)pat, (STRPTR)e->name) &&
            !(e->cmd[0] && MatchPatternNoCase((STRPTR)pat, (STRPTR)FilePart((STRPTR)e->cmd))))
            continue;
        {
            char clis[12];
            if (e->cli)
                snprintf(clis, sizeof(clis), "%ld", (long)e->cli);
            else
                strcpy(clis, "-");
            snprintf(line, sizeof(line), "%4d %-6s %6lu %5lu %4s  %-4s  %s%s%s%s\n",
                     (int)e->pri, e->state < 7 ? st[e->state] : "?",
                     (unsigned long)e->stack, (unsigned long)e->used, clis,
                     e->type == NT_PROCESS ? "proc" : "task",
                     e->name, e->cmd[0] ? " (" : "", e->cmd, e->cmd[0] ? ")" : "");
        }
        FPuts(Output(), (STRPTR)line);
        shown++;
    }
    snprintf(line, sizeof(line), "%d of %d tasks\n", shown, nt);
    FPuts(Output(), (STRPTR)line);
    if (UtilityBase)
        CloseLibrary(UtilityBase);
    FreeArgs(rd);
    return shown ? RETURN_OK : RETURN_WARN;
}
