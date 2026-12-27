/* zwatch - inside a test Amiga: when the file DIR/dump appears, what every
 * task is waiting for and its stack go to DIR/dump.out. It runs above all
 * else, so that it also answers when the machine looks frozen. */
#include <proto/exec.h>
#include <proto/dos.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <dos/dosextens.h>
#include <stdio.h>
#include <string.h>

#define LONGS 160
static struct { char name[60]; ULONG t, state, wait, recvd, sp; LONG pri; int n; ULONG s[LONGS]; } T[60];
static int n;

static void take(struct Task *t)
{
    ULONG *sp = (ULONG *)t->tc_SPReg;
    if (n >= 60 || t == FindTask(NULL)) return;
    strncpy(T[n].name, t->tc_Node.ln_Name ? t->tc_Node.ln_Name : "?", 59);
    if (t->tc_Node.ln_Type == NT_PROCESS) {
        struct CommandLineInterface *c = BADDR(((struct Process *)t)->pr_CLI);
        UBYTE *b = c ? BADDR(c->cli_CommandName) : NULL;
        if (b && *b) { memcpy(T[n].name, b + 1, *b < 59 ? *b : 59); T[n].name[*b < 59 ? *b : 59] = 0; }
    }
    T[n].t = (ULONG)t; T[n].state = t->tc_State; T[n].wait = t->tc_SigWait; T[n].recvd = t->tc_SigRecvd;
    T[n].pri = t->tc_Node.ln_Pri; T[n].sp = (ULONG)sp;
    for (T[n].n = 0; T[n].n < LONGS && (APTR)(sp + T[n].n) < t->tc_SPUpper; T[n].n++) T[n].s[T[n].n] = sp[T[n].n];
    n++;
}

/* read from outside, through the emulator's memory (farm.py: frozen()): the
 * last interrupts, with the supervisor stack that says where they came in */
static struct { char magic[12]; ULONG self, base, at; ULONG r[64][48]; ULONG alert, task, sp, usp, last[4]; } W;
static struct Interrupt vb;
ULONG tick(void)
{
    ULONG *r = W.r[W.at++ & 63], *p;
    int i;
    /* a copy: with a variable that IS sp gcc read with (sp)+, and a sound
     * interrupt in that loop wrote over the stack: random crashes */
    __asm volatile("move.l sp,%0" : "=a"(p));
    for (i = 0; i < 47; i++) r[i] = p[i];
    r[47] = (ULONG)SysBase->ThisTask;
    return 0;
}
extern void tick0(void);
__asm(".globl _tick0\n_tick0:\ntick0: movem.l d2-d7/a2-a4,-(sp)\n jsr _tick\n movem.l (sp)+,d2-d7/a2-a4\n moveq #0,d0\n rts");

/* a Software Failure: held here, for the farm to read who and where */
void alerted(ULONG *sp)
{
    if (W.alert) for (;;) ;
    W.sp = (ULONG)sp; W.task = (ULONG)SysBase->ThisTask; W.alert = sp[7];
    Forbid();
    for (;;) ;
}
extern void alert0(void);
__asm(".globl _alert0\n_alert0: movem.l d0-d7/a0-a6,-(sp)\n pea (sp)\n jsr _alerted");

/* and somebody who starts the machine again */
extern void reboot0(void);
__asm(".globl _reboot0\n_reboot0: move.l #0xC01DB007,d7\n movem.l d0-d7/a0-a6,-(sp)\n pea (sp)\n jsr _alerted");

/* the kernel's own way out (an alert in an interrupt, a broken memory list)
 * does not call ColdReboot() but jumps to the code behind it: caught there */
void resetting(ULONG *sp, ULONG usp)
{
    int i;
    if (!W.alert) {
        W.sp = (ULONG)sp; W.usp = usp; W.task = (ULONG)SysBase->ThisTask;
        for (i = 0; i < 4; i++) W.last[i] = (ULONG)SysBase->LastAlert[i];
        W.alert = 0xDEADB007;
    }
    for (;;) ;
}
extern void reset0(void);
__asm(".globl _reset0\n_reset0: movem.l d0-d7/a0-a6,-(sp)\n move.l sp,a1\n .chip 68020\n move.l usp,a0\n move.l a0,-(sp)\n move.l a1,-(sp)\n jsr _resetting");

static void catch(UWORD *c)
{
    int i;
    for (i = 0; i < 100; i++)
        if (c[i] == 0x41F9 && c[i + 1] == 0x0100 && c[i + 2] == 0 && (ULONG)c < 0x60000000 && !((ULONG)c >= 0xF80000 && (ULONG)c < 0x1000000)) {
            *(ULONG *)(c + i + 1) = (ULONG)reset0; c[i] = 0x4EF9; i += 2;
        }
    CacheClearU();
}

int main(int argc, char **argv)
{
    static char p[100], o[100], l[200];
    struct Process *me = (struct Process *)FindTask(NULL);
    if (argc < 2) return 20;
    sprintf(p, "%sdump", argv[1]); sprintf(o, "%sdump.out", argv[1]);
    me->pr_WindowPtr = (APTR)-1;
    SetTaskPri((struct Task *)me, 19);
    memcpy(W.magic, "ZwAtChMe", 8); memcpy(W.magic + 8, "gIc!", 4);
    W.self = (ULONG)&W; W.base = (ULONG)SysBase;
    vb.is_Node.ln_Type = NT_INTERRUPT; vb.is_Node.ln_Name = (char *)"zwatch"; vb.is_Code = (APTR)tick0;
    AddIntServer(5, &vb);
    SetFunction((struct Library *)SysBase, -108, (APTR)alert0); catch((UWORD *)SetFunction((struct Library *)SysBase, -726, (APTR)reboot0)); CacheClearU();
    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        BPTR f = Lock((STRPTR)p, SHARED_LOCK);
        struct Node *t;
        int i, k;
        if (!f) { Delay(25); continue; }
        UnLock(f); DeleteFile((STRPTR)p);
        n = 0;
        Disable();
        for (t = SysBase->TaskReady.lh_Head; t->ln_Succ; t = t->ln_Succ) take((struct Task *)t);
        for (t = SysBase->TaskWait.lh_Head; t->ln_Succ; t = t->ln_Succ) take((struct Task *)t);
        Enable();
        if ((f = Open((STRPTR)o, MODE_NEWFILE))) {
            for (i = 0; i < n; i++) {
                sprintf(l, "TASK %08lx pri %ld %s wait %08lx has %08lx sp %08lx | %s\n", T[i].t, T[i].pri,
                        T[i].state == TS_READY ? "READY" : "waits", T[i].wait, T[i].recvd, T[i].sp, T[i].name);
                FPuts(f, (STRPTR)l);
                for (k = 0; k < T[i].n; k++) {
                    sprintf(l, "%08lx%s", T[i].s[k], k % 8 == 7 || k == T[i].n - 1 ? "\n" : " ");
                    FPuts(f, (STRPTR)l);
                }
            }
            Close(f);
        }
    }
    RemIntServer(5, &vb);
    return 0;
}
