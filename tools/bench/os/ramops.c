/* ramops DIR N [WATCH]: time each DOS call N times in DIR (must exist), microseconds per call; WATCH = a path to notify on. Build: m68k-amigaos-gcc -O2 -m68020 -noixemul -s -o ramops ramops.c */
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <devices/timer.h>
#include <dos/notify.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
struct Device *TimerBase; static struct timerequest tr; static ULONG efreq;
static ULONG now(void){ struct EClockVal e; efreq = ReadEClock(&e); return e.ev_lo; }
static char dir[256]; static int N;
static void nm(char *b, int i, int abs){ if (abs) sprintf(b, "%s/f%05d", dir, i); else sprintf(b, "f%05d", i); }
static char buf[1024]; static struct MsgPort *np; static ULONG nmsg;
static void drain(void){ struct Message *m; if (!np) return; while ((m = GetMsg(np))) { nmsg++; ReplyMsg(m); } }
#define T(label, stmt) { ULONG t0 = now(), per; for (i = 0; i < N; i++) { stmt; drain(); } per = (now()-t0)*100/N; printf("%-28s %6lu us  notes %lu\n", label, per*10000/efreq, nmsg); nmsg = 0; }
int main(int argc, char **argv)
{
    int i; char b[300]; BPTR fh, l, old; struct DateStamp ds; DateStamp(&ds);
    if (argc < 3) return 20; strcpy(dir, argv[1]); N = atoi(argv[2]);
    if (OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)&tr, 0)) return 20;
    TimerBase = tr.tr_node.io_Device;
    memset(buf, 'x', sizeof buf);
    struct NotifyRequest nr; memset(&nr, 0, sizeof nr);
    if (argc > 3) { np = CreateMsgPort(); nr.nr_Name = argv[3]; nr.nr_Flags = NRF_SEND_MESSAGE; nr.nr_stuff.nr_Msg.nr_Port = np;
        if (!StartNotify(&nr)) { printf("no notify\n"); np = NULL; } else printf("watching %s\n", argv[3]); }
    T("create+write1k+close", nm(b,i,1); fh = Open(b, MODE_NEWFILE); Write(fh, buf, 1000); Close(fh))
    T("lock/unlock", nm(b,i,1); l = Lock(b, SHARED_LOCK); UnLock(l))
    T("open old/close", nm(b,i,1); fh = Open(b, MODE_OLDFILE); Close(fh))
    T("open old/read/close", nm(b,i,1); fh = Open(b, MODE_OLDFILE); Read(fh, buf, 1024); Close(fh))
    T("SetFileDate", nm(b,i,1); SetFileDate(b, &ds))
    T("SetProtection", nm(b,i,1); SetProtection(b, 0))
    T("SetComment", nm(b,i,1); SetComment(b, "c"))
    l = Lock(dir, SHARED_LOCK); old = CurrentDir(l);
    T("rel lock/unlock", nm(b,i,0); BPTR k = Lock(b, SHARED_LOCK); UnLock(k))
    T("rel SetFileDate", nm(b,i,0); SetFileDate(b, &ds))
    CurrentDir(old); UnLock(l);
    T("DeleteFile", nm(b,i,1); DeleteFile(b))
    T("create empty+close", nm(b,i,1); fh = Open(b, MODE_NEWFILE); Close(fh))
    T("DeleteFile", nm(b,i,1); DeleteFile(b))
    if (np) { EndNotify(&nr); drain(); DeleteMsgPort(np); }
    CloseDevice((struct IORequest *)&tr);
    return 0;
}
