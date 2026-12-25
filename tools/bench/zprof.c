/* zprof - where the processor is: every 1/50 s the program counter, the task and the top of its stack, until
 * CTRL C; then all of it goes to the file named (tools/farm/prof.py makes a table of it) */
#include <proto/exec.h>
#include <proto/dos.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <string.h>
#define DEEP 60
#define MAX  6000
typedef struct { ULONG pc, task, s[DEEP]; char name[16]; } Sample;
static Sample *V;
static volatile ULONG at;
static struct Interrupt vb;
static ULONG usp(void) { register ULONG r __asm("a0"); __asm volatile("move.l usp,%0" : "=a"(r)); return r; }
ULONG tick(void)
{
    UWORD *p;
    int i;
    Sample *v = V + at;
    struct Task *t = SysBase->ThisTask;
    __asm volatile("move.l sp,%0" : "=a"(p));   /* a copy: see zwatch.c */
    if (at >= MAX) return 0;
    for (i = 0; i < 80; i++)            /* SR, PC, $006C: the frame of a level 3 interrupt */
        if (p[i + 3] == 0x006c && !(p[i] & 0x18e0)) break;
    if (i == 80) return 0;
    v->pc = (p[i] & 0x2000) ? 1 : *(ULONG *)(p + i + 1); v->task = (ULONG)t;
    if (t && t->tc_State != TS_RUN) {   /* every task waits: exec leaves the last one there */
        strcpy(v->name, "(idle)"); v->pc = 1; at++;
        return 0;
    }
    if (t) {
        const char *n = t->tc_Node.ln_Name;
        struct CommandLineInterface *c = t->tc_Node.ln_Type == NT_PROCESS ? BADDR(((struct Process *)t)->pr_CLI) : NULL;
        int k = 15;
        if (c && c->cli_CommandName && *(UBYTE *)BADDR(c->cli_CommandName)) {
            n = (char *)BADDR(c->cli_CommandName); k = *n++;
            if (k > 15) { n += k - 15; k = 15; }
        }
        for (i = 0; n && i < k && n[i]; i++) v->name[i] = n[i];
        for (i = 0; i < 80; i++) if (p[i + 3] == 0x006c && !(p[i] & 0x18e0)) break;
    }
    if (t && !(p[i] & 0x2000)) {
        ULONG *u = (ULONG *)usp();
        for (i = 0; i < DEEP; i++) v->s[i] = (APTR)(u + i) < t->tc_SPUpper && (APTR)u >= t->tc_SPLower ? u[i] : 0;
    }
    at++;
    return 0;
}
extern void tick0(void);
__asm(".globl _tick0\n_tick0:\n movem.l d2-d7/a2-a4,-(sp)\n jsr _tick\n movem.l (sp)+,d2-d7/a2-a4\n moveq #0,d0\n rts");
int main(int argc, char **argv)
{
    BPTR f;
    if (argc < 2 || !(V = AllocVec(sizeof(Sample) * MAX, MEMF_FAST | MEMF_CLEAR))) return 20;
    vb.is_Node.ln_Type = NT_INTERRUPT; vb.is_Node.ln_Pri = 100; vb.is_Node.ln_Name = (char *)"zprof"; vb.is_Code = (APTR)tick0;
    AddIntServer(5, &vb);
    Wait(SIGBREAKF_CTRL_C);
    RemIntServer(5, &vb);
    if ((f = Open((STRPTR)argv[1], MODE_NEWFILE))) { Write(f, V, at * sizeof(Sample)); Close(f); }
    FreeVec(V);
    return 0;
}
