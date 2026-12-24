/* zspeed.c - is the emulated Amiga as fast as a real one?
 * Counts, over 50 video frames each: dbra turns (cached: 6 clocks on a
 * 68020), 32-bit writes and reads in chip and fast RAM, and blitter words. */
#include <exec/memory.h>
#include <exec/execbase.h>
#include <graphics/gfxbase.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/timer.h>
#include <devices/timer.h>
#include <stdio.h>
extern struct Custom __far custom;
struct Device *TimerBase;
static double sec(void) { struct EClockVal e; static double f; ULONG r = ReadEClock(&e); f = r; return (e.ev_hi * 4294967296.0 + e.ev_lo) / f; }
static void turns(ULONG n) { __asm volatile("1: subq.l #1,%0\n bne.s 1b" : "+d"(n)); }
static void wr(ULONG *p, ULONG n) { __asm volatile("1: move.l %1,(%0)+\n move.l %1,(%0)+\n move.l %1,(%0)+\n move.l %1,(%0)+\n subq.l #1,%1\n bne.s 1b" : "+a"(p), "+d"(n)); }
static void rd(ULONG *p, ULONG n) { __asm volatile("1: move.l (%0)+,%%d1\n move.l (%0)+,%%d1\n move.l (%0)+,%%d1\n move.l (%0)+,%%d1\n subq.l #1,%1\n bne.s 1b" : "+a"(p), "+d"(n) : : "d1"); }
int main(void)
{
    static struct timerequest tr;
    double t; int k; ULONG *m;
    OpenDevice("timer.device", UNIT_ECLOCK, &tr.tr_node, 0); TimerBase = tr.tr_node.io_Device;
    printf("CPU flags %x, Chip %lu KB, Fast %lu KB, %d Hz, %s\n", SysBase->AttnFlags, AvailMem(MEMF_CHIP | MEMF_TOTAL) >> 10,
           AvailMem(MEMF_FAST | MEMF_TOTAL) >> 10, SysBase->VBlankFrequency, GfxBase->ChipRevBits0 & 8 ? "AGA" : "ECS/OCS");
    t = sec(); for (k = 0; k < 10; k++) WaitTOF(); t = sec() - t; printf("frame %.2f ms\n", t * 100);
    Forbid(); t = sec(); turns(1000000); t = sec() - t; Permit(); printf("loop: %.0f thousand turns/s\n", 1000 / t);
    for (k = 0; k < 2; k++) {
        if (!(m = AllocMem(65536, k ? MEMF_FAST : MEMF_CHIP))) continue;
        Forbid(); t = sec(); { int i; for (i = 0; i < 8; i++) wr(m, 4096); } t = sec() - t; Permit();
        printf("%s write %.2f MB/s", k ? "fast" : "chip", 0.5 / t);
        Forbid(); t = sec(); { int i; for (i = 0; i < 8; i++) rd(m, 4096); } t = sec() - t; Permit();
        printf(", read %.2f MB/s\n", 0.5 / t);
        if (!k) {
            int i; OwnBlitter(); WaitBlit(); t = sec();
            for (i = 0; i < 20; i++) { WaitBlit(); custom.bltcon0 = 0x09f0; custom.bltcon1 = 0; custom.bltafwm = custom.bltalwm = 0xffff; custom.bltamod = custom.bltdmod = 0;
                custom.bltapt = m; custom.bltdpt = m + 8192; custom.bltsize = (512 << 6) | 32; }
            WaitBlit(); t = sec() - t; DisownBlitter(); printf("blitter copy %.2f MB/s\n", 20 * 32768 / 1e6 / t);
        }
        FreeMem(m, 65536);
    }
    CloseDevice(&tr.tr_node);
    return 0;
}
