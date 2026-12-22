/*
 * ZorroMeter - meters for the Workbench screen: clock, CPU, memory,
 * disks and network. Part of the Zorro package (AmigaOS 3.2+, 68020+).
 *
 * A slim bar at the right edge of the screen: when the Zorro desktop is
 * open, ZorroMeter sits on it without borders (drag it with the left
 * button; near the edge it docks again) and stays in front of it; with
 * Auto-Hide only a thin strip stays, and the bar slides out when the
 * pointer comes to it. Without the Zorro desktop, a small window.
 * The meters are drawn as bars, gauges or graphs (menu, or STYLE=).
 *
 * CPU: a task at the lowest priority counts while nothing else runs; the
 * load is what is missing from the most it can count (measured at the
 * start). Like every Amiga CPU meter it keeps the CPU from sleeping, so
 * an emulator set to idle (FS-UAE cpu_idle) works harder: CPU=NO.
 *
 * Network: any bsdsocket.library stack. With Roadshow each interface
 * shows its address, state and traffic, whatever the card (A2065,
 * X-Surf, Plipbox, PPP, genet.device or wifipi.device on a PiStorm);
 * with other stacks the address of the machine. A wireless SANA-II
 * device (wifipi.device, prism2.device ...) also shows its network name
 * and signal; it is asked only when it lists those commands.
 *
 * Tool types / arguments: CPU=NO, NET=NO, DISKS=NO, WIDTH=<pixels>,
 * MODE=AUTO|WINDOW|WIDGET, STYLE=BARS|GAUGES|GRAPHS, AUTOHIDE=YES, NETUP="command", NETDOWN="command" (%i = the
 * interface; defaults are Roadshow's ConfigureNetInterface).
 */
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <devices/timer.h>
#include <devices/newstyle.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxmacros.h>
#include <graphics/layers.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/icon.h>
#include <proto/timer.h>
#include <proto/utility.h>
#include <proto/layers.h>
#include <proto/wb.h>
#include <libraries/bsdsocket.h>
#include <proto/bsdsocket.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <dos/datetime.h>
#include <graphics/gfxbase.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define VERSION "0.2"
#ifdef ZDEBUG
static void tr(const char *m)
{
    BPTR fh = Open((STRPTR)"RAM:zm.trace", MODE_READWRITE);
    if (fh) { Seek(fh, 0, OFFSET_END); Write(fh, (APTR)m, strlen(m)); Write(fh, "\n", 1); Close(fh); }
}
#define TR(x) tr(x)
#else
#define TR(x) ((void)0)
#endif
const char zm_version[] = "$VER: ZorroMeter " VERSION " (22.12.2026)";

/* __stack alone does nothing with libnix: its swapstack module must be
 * linked too, or we run on the 4 KB of a plain "Run" and overflow it
 * (seen as random crashes and hangs) */
extern void __stkinit(void);
void *__stkinit_ref = __stkinit;
unsigned long __stack = 16384;

extern struct ExecBase *SysBase;
struct Library *SocketBase;
struct Device *TimerBase;

/* ------------------------------------------------------------------ */
/* SANA-II (devices/sana2.h, sana2wireless.h by Neil Cafferkey)         */

#define SANA2_MAX_ADDR_BYTES 16
struct IOSana2Req {
    struct IORequest ios2_Req;
    ULONG ios2_WireError;
    ULONG ios2_PacketType;
    UBYTE ios2_SrcAddr[SANA2_MAX_ADDR_BYTES];
    UBYTE ios2_DstAddr[SANA2_MAX_ADDR_BYTES];
    ULONG ios2_DataLength;
    VOID *ios2_Data;
    VOID *ios2_StatData;
    VOID *ios2_BufferManagement;
};
struct Sana2SignalQuality {
    LONG SignalLevel;           /* dBm */
    LONG NoiseLevel;            /* dBm */
};
#define S2_Dummy            (TAG_USER + 0xb0000)
#define S2_CopyToBuff       (S2_Dummy + 1)
#define S2_CopyFromBuff     (S2_Dummy + 2)
#define S2_GETSIGNALQUALITY 0xc010
#define S2_GETNETWORKINFO   0xc014
#define S2INFO_SSID         (TAG_USER + 0)

/* ------------------------------------------------------------------ */
/* settings and state                                                  */

static struct {
    BOOL cpu, net, disks;
    int  width;
    int  mode;                  /* 0 auto, 1 window, 2 widget */
    char netup[128], netdown[128];
    int  style;                 /* STYLE_BARS ... */
    BOOL autohide;
} cfg = { TRUE, TRUE, TRUE, 100, 0,
          "C:ConfigureNetInterface %i ONLINE", "C:ConfigureNetInterface %i OFFLINE",
          0, FALSE };

#define STYLE_BARS   0
#define STYLE_GAUGES 1
#define STYLE_GRAPHS 2

#define MAXVOL  10
#define MAXIF   6
#define HIST    96

/* the last values, one a second, for the graphs */
struct Hist { ULONG v[HIST]; UWORD n; };

static void hpush(struct Hist *h, ULONG v)
{
    if (h->n < HIST)
        h->v[h->n++] = v;
    else {
        memmove(h->v, h->v + 1, (HIST - 1) * sizeof(ULONG));
        h->v[HIST - 1] = v;
    }
}

static ULONG hpeak(struct Hist *h, ULONG least)
{
    UWORD i;
    for (i = 0; i < h->n; i++)
        if (h->v[i] > least) least = h->v[i];
    return least;
}

static struct Screen *scr;
static struct DrawInfo *dri;
static struct Window *win;
static struct Menu *menus;
static struct TextFont *font;
static BOOL ownfont = TRUE;
static BOOL widget;
static WORD fh, fb;             /* font height, baseline */

/* CPU */
static volatile ULONG idlecount;
static volatile BOOL idlerun;
static struct Task *idletask;
static ULONG idlemax;           /* counts per second with nothing else running */
static struct Hist hcpu, hchip, hfast;
static int cpuload = -1;

/* disks */
struct Vol { char name[32]; ULONG total, used, bpb; BOOL ok; };
static struct Vol vols[MAXVOL];
static int nvols;

/* network */
struct NetIf {
    char name[24], dev[40];
    LONG unit, state;
    char addr[20];
    ULONG lastin, lastout;      /* low 32 bits */
    ULONG ratein, rateout;      /* bytes/s */
    BOOL havebytes;
    BOOL wireless;              /* the device has S2_GETSIGNALQUALITY */
    BOOL wchecked;
    LONG signal;                /* dBm, 0 = unknown */
    char ssid[34];
    struct Hist hin;            /* bytes/s in */
};
static struct NetIf ifs[MAXIF];
static int nifs;
static BOOL roadshow;
static char netmsg[48];

/* ------------------------------------------------------------------ */
/* small helpers                                                       */

static void fmt_rate(char *b, ULONG len, ULONG bps)
{
    if (bps >= 1024 * 1024)
        snprintf(b, len, "%ld.%ldM", (long)(bps >> 20), (long)(((bps & 0xfffff) * 10) >> 20));
    else if (bps >= 1024)
        snprintf(b, len, "%ld.%ldK", (long)(bps >> 10), (long)(((bps & 0x3ff) * 10) >> 10));
    else
        snprintf(b, len, "%ldB", (long)bps);
}

/* ------------------------------------------------------------------ */
/* CPU: the idle counter                                               */

#define COUNT_CHUNK 256

static void idle_entry(void)
{
    while (idlerun) {
        int i;
        for (i = 0; i < COUNT_CHUNK; i++)
            idlecount++;
    }
    Forbid();
    idletask = NULL;            /* we are done; Forbid() until we exit */
}

/* the most the loop counts in a second, measured with everything else
 * held for 60 ms */
static void calibrate(void)
{
    struct EClockVal t0, t1;
    ULONG efreq, ticks, n = 0;
    efreq = ReadEClock(&t0);
    ticks = efreq * 60 / 1000;
    Forbid();
    ReadEClock(&t0);
    for (;;) {
        int i;
        for (i = 0; i < COUNT_CHUNK; i++)
            idlecount++;
        n += COUNT_CHUNK;
        ReadEClock(&t1);
        if (t1.ev_lo - t0.ev_lo >= ticks)
            break;
    }
    Permit();
    idlemax = (ULONG)((double)n * efreq / (double)(t1.ev_lo - t0.ev_lo));
    /* the real loop has no ReadEClock in it: a little faster */
    idlemax += idlemax / 20;
}

static BOOL cpu_start(void)
{
    calibrate();
    idlerun = TRUE;
    idlecount = 0;
    idletask = (struct Task *)CreateNewProcTags(NP_Entry, (ULONG)idle_entry,
                                                NP_Name, (ULONG)"ZorroMeter idle",
                                                NP_Priority, -128,
                                                NP_StackSize, 4096, TAG_DONE);
    return idletask != NULL;
}

static void cpu_stop(void)
{
    if (!idletask)
        return;
    idlerun = FALSE;
    Forbid();
    if (idletask)
        SetTaskPri(idletask, 0);    /* let it see that and end */
    Permit();
    while (idletask)
        Delay(1);
}

/* per second (dt in microseconds since the last call) */
static void cpu_sample(ULONG dt)
{
    ULONG c = idlecount, per;
    int load;
    idlecount = 0;
    if (!dt)
        return;
    per = (ULONG)((double)c * 1000000.0 / dt);
    if (per > idlemax)
        idlemax = per;          /* we learn the real top */
    load = 100 - (int)((double)per * 100.0 / idlemax + 0.5);
    if (load < 0) load = 0;
    if (load > 100) load = 100;
    cpuload = load;
    hpush(&hcpu, load);
}

/* ------------------------------------------------------------------ */
/* disks                                                               */

static void read_disks(void)
{
    struct DosList *dl;
    char names[MAXVOL][32];
    int n = 0, i;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin = me->pr_WindowPtr;
    static struct InfoData id __attribute__((aligned(4)));

    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES)) && n < MAXVOL) {
        UBYTE *b = BADDR(dl->dol_Name);
        int l;
        if (!dl->dol_Task || !b)
            continue;
        l = b[0] > 30 ? 30 : b[0];
        memcpy(names[n], b + 1, l);
        names[n][l] = 0;
        n++;
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);

    me->pr_WindowPtr = (APTR)-1;
    nvols = 0;
    for (i = 0; i < n; i++) {
        char path[40];
        BPTR lk;
        struct Vol *v = &vols[nvols];
        snprintf(path, sizeof(path), "%s:", names[i]);
        v->ok = FALSE;
        if ((lk = Lock((STRPTR)path, SHARED_LOCK))) {
            if (Info(lk, &id) && id.id_NumBlocks) {
                ULONG bpb = id.id_BytesPerBlock ? id.id_BytesPerBlock : 512;
                v->total = (ULONG)((double)id.id_NumBlocks * bpb / 1024);
                v->used = (ULONG)((double)id.id_NumBlocksUsed * bpb / 1024);
                v->ok = TRUE;
            }
            UnLock(lk);
        }
        if (v->ok) {
            strcpy(v->name, names[i]);
            nvols++;
        }
    }
    me->pr_WindowPtr = oldwin;
    /* the boot volume first */
    {
        char sys[40];
        BPTR lk = Lock((STRPTR)"SYS:", SHARED_LOCK);
        if (lk && NameFromLock(lk, sys, sizeof(sys))) {
            char *c = strchr(sys, ':');
            if (c) *c = 0;
            for (i = 1; i < nvols; i++)
                if (!Stricmp((STRPTR)vols[i].name, (STRPTR)sys)) {
                    struct Vol t = vols[i];
                    memmove(&vols[1], &vols[0], i * sizeof(struct Vol));
                    vols[0] = t;
                    break;
                }
        }
        if (lk) UnLock(lk);
    }
}

/* ------------------------------------------------------------------ */
/* network                                                             */

static ULONG no_copy(register APTR to __asm("a0"), register APTR from __asm("a1"),
                     register ULONG n __asm("d0"))
{
    (void)to; (void)from; (void)n;
    return FALSE;
}

static struct TagItem bufftags[] = {
    { S2_CopyToBuff, (ULONG)no_copy },
    { S2_CopyFromBuff, (ULONG)no_copy },
    { TAG_DONE, 0 }
};

/* signal and network name of a wireless SANA-II device; FALSE when it is
 * not one. Commands are sent only if the device lists them. */
static BOOL wireless_query(struct NetIf *f)
{
    struct MsgPort *mp;
    struct IOSana2Req *io;
    BOOL ok = FALSE;

    if (f->wchecked && !f->wireless)
        return FALSE;
    if (!f->dev[0] || !(mp = CreateMsgPort()))
        return FALSE;
    if (!(io = (struct IOSana2Req *)CreateIORequest(mp, sizeof(struct IOSana2Req)))) {
        DeleteMsgPort(mp);
        return FALSE;
    }
    io->ios2_BufferManagement = bufftags;
    if (OpenDevice((STRPTR)f->dev, f->unit, (struct IORequest *)io, 0) == 0) {
        if (!f->wchecked) {
            /* does it know S2_GETSIGNALQUALITY? */
            struct NSDeviceQueryResult q;
            struct IOStdReq *sio = (struct IOStdReq *)io;
            f->wchecked = TRUE;
            memset(&q, 0, sizeof(q));
            sio->io_Command = NSCMD_DEVICEQUERY;
            sio->io_Data = &q;
            sio->io_Length = sizeof(q);
            if (DoIO((struct IORequest *)io) == 0 && q.nsdqr_SupportedCommands) {
                UWORD *c;
                for (c = (UWORD *)q.nsdqr_SupportedCommands; *c; c++)
                    if (*c == S2_GETSIGNALQUALITY)
                        f->wireless = TRUE;
            }
        }
        if (f->wireless) {
            struct Sana2SignalQuality sq;
            APTR pool;
            memset(&sq, 0, sizeof(sq));
            io->ios2_Req.io_Command = S2_GETSIGNALQUALITY;
            io->ios2_StatData = &sq;
            if (DoIO((struct IORequest *)io) == 0) {
                f->signal = sq.SignalLevel;
                ok = TRUE;
            } else
                f->signal = 0;
            f->ssid[0] = 0;
            if ((pool = CreatePool(MEMF_ANY, 1024, 512))) {
                io->ios2_Req.io_Command = S2_GETNETWORKINFO;
                io->ios2_Data = pool;
                io->ios2_StatData = NULL;
                if (DoIO((struct IORequest *)io) == 0 && io->ios2_StatData) {
                    struct TagItem *t = FindTagItem(S2INFO_SSID, (struct TagItem *)io->ios2_StatData);
                    if (t && t->ti_Data) {
                        strncpy(f->ssid, (char *)t->ti_Data, sizeof(f->ssid) - 1);
                        f->ssid[sizeof(f->ssid) - 1] = 0;
                    }
                }
                DeletePool(pool);
            }
        }
        CloseDevice((struct IORequest *)io);
    }
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(mp);
    return ok;
}

static BOOL is_roadshow(struct Library *b)
{
    /* Roadshow's interface calls are LVO -456 .. -468 */
    if (b->lib_Version < 4 || b->lib_NegSize < 468)
        return FALSE;
    return b->lib_IdString && strstr((char *)b->lib_IdString, "Roadshow") != NULL;
}

/* the machine's address with any stack: a UDP socket "connected"
 * outwards (nothing is sent) knows which local address it would use */
static BOOL local_address(char *out, ULONG len)
{
    LONG s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a;
    LONG al = sizeof(a);
    BOOL ok = FALSE;
    if (s < 0)
        return FALSE;
    memset(&a, 0, sizeof(a));
    a.sin_len = sizeof(a);
    a.sin_family = AF_INET;
    a.sin_port = 53;
    a.sin_addr.s_addr = 0x01010101;     /* 1.1.1.1 */
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) == 0 &&
        getsockname(s, (struct sockaddr *)&a, &al) == 0 && a.sin_addr.s_addr) {
        ULONG ip = a.sin_addr.s_addr;
        snprintf(out, len, "%ld.%ld.%ld.%ld", (long)(ip >> 24), (long)((ip >> 16) & 255),
                 (long)((ip >> 8) & 255), (long)(ip & 255));
        ok = TRUE;
    }
    CloseSocket(s);
    return ok;
}

static void read_net(ULONG dt, BOOL slow)
{
    netmsg[0] = 0;
    if (!SocketBase && !(SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 3))) {
        nifs = 0;
        strcpy(netmsg, "No TCP/IP stack");
        return;
    }
    roadshow = is_roadshow(SocketBase);
    if (!roadshow) {
        nifs = 0;
        if (!local_address(netmsg, sizeof(netmsg)))
            strcpy(netmsg, "Not connected");
        return;
    }
    {
        struct List *l = ObtainInterfaceList();
        struct Node *n;
        static struct NetIf old[MAXIF];
        int nold = nifs, i;
        memcpy(old, ifs, sizeof(old));
        nifs = 0;
        if (!l)
            return;
        for (n = l->lh_Head; n->ln_Succ && nifs < MAXIF; n = n->ln_Succ) {
            struct NetIf *f = &ifs[nifs];
            STRPTR dev = NULL;
            LONG unit = 0, state = SM_Down;
            struct sockaddr_in a;
            SBQUAD_T in, out;
            if (!n->ln_Name || !Stricmp((STRPTR)n->ln_Name, (STRPTR)"lo0"))
                continue;
            memset(f, 0, sizeof(*f));
            strncpy(f->name, n->ln_Name, sizeof(f->name) - 1);
            for (i = 0; i < nold; i++)
                if (!strcmp(old[i].name, f->name)) {
                    *f = old[i];
                    break;
                }
            memset(&a, 0, sizeof(a));
            memset(&in, 0, sizeof(in));
            memset(&out, 0, sizeof(out));
            if (QueryInterfaceTags((STRPTR)f->name,
                                   IFQ_DeviceName, (ULONG)&dev,
                                   IFQ_DeviceUnit, (ULONG)&unit,
                                   IFQ_State, (ULONG)&state,
                                   IFQ_Address, (ULONG)&a,
                                   TAG_DONE) != 0)
                continue;
            if (dev) {
                strncpy(f->dev, (char *)dev, sizeof(f->dev) - 1);
                f->dev[sizeof(f->dev) - 1] = 0;
            }
            f->unit = unit;
            f->state = state;
            if (a.sin_addr.s_addr) {
                ULONG ip = a.sin_addr.s_addr;
                snprintf(f->addr, sizeof(f->addr), "%ld.%ld.%ld.%ld", (long)(ip >> 24),
                         (long)((ip >> 16) & 255), (long)((ip >> 8) & 255), (long)(ip & 255));
            } else
                f->addr[0] = 0;
            if (QueryInterfaceTags((STRPTR)f->name, IFQ_GetBytesIn, (ULONG)&in,
                                   IFQ_GetBytesOut, (ULONG)&out, TAG_DONE) == 0) {
                if (f->havebytes && dt) {
                    f->ratein = (ULONG)((double)(in.sbq_Low - f->lastin) * 1000000.0 / dt);
                    f->rateout = (ULONG)((double)(out.sbq_Low - f->lastout) * 1000000.0 / dt);
                    hpush(&f->hin, f->ratein);
                }
                f->lastin = in.sbq_Low;
                f->lastout = out.sbq_Low;
                f->havebytes = TRUE;
            }
            nifs++;
        }
        ReleaseInterfaceList(l);
        if (slow)
            for (i = 0; i < nifs; i++)
                if (ifs[i].state == SM_Up || ifs[i].state == SM_Online)
                    wireless_query(&ifs[i]);
        if (!nifs)
            strcpy(netmsg, "No network interface");
    }
}

/* NETUP/NETDOWN for each interface (or once, without %i) */
static void net_command(BOOL up)
{
    const char *tpl = up ? cfg.netup : cfg.netdown;
    char cmd[256];
    int i, n = strstr(tpl, "%i") && nifs ? nifs : 1;
    for (i = 0; i < n; i++) {
        const char *p = tpl;
        char *o = cmd;
        while (*p && o < cmd + sizeof(cmd) - 32) {
            if (p[0] == '%' && p[1] == 'i') {
                strcpy(o, nifs ? ifs[i].name : "");
                o += strlen(o);
                p += 2;
            } else
                *o++ = *p++;
        }
        *o = 0;
        {
            BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE);
            /* the result shows in the meter; Roadshow's commands also
             * report success, so no output window */
            BPTR out = Open((STRPTR)"NIL:", MODE_NEWFILE);
            if (SystemTags((STRPTR)cmd, SYS_Input, (ULONG)in, SYS_Output, (ULONG)out,
                           SYS_Asynch, TRUE, NP_StackSize, 16384, TAG_DONE) == -1) {
                if (in) Close(in);
                if (out) Close(out);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

#define PAD 4
#define TICK_US 200000          /* the timer; the meters change once a second */
#define HANDLE_W 4              /* what stays of the bar with Auto-Hide */
#define GRAPH_H 16
#define BAR_H 6

static WORD ox, oy, cw;         /* where the meters go, and their width */
static BOOL collapsed;
static LONG pgreen = -1, pamber = -1, pred = -1, ptrack = -1;
static struct RastPort mrp;     /* to measure, without a window */

/* a half circle in 120 steps, from the left (0) to the right (120), x1024 */
#define GSTEPS 120
static const WORD gcos[GSTEPS + 1] = { -1024, -1024, -1023, -1021, -1018, -1015, -1011, -1007, -1002, -996, -989, -982, -974, -965, -956, -946, -935, -924, -912, -900, -887, -873, -859, -844, -828, -812, -796, -779, -761, -743, -724, -705, -685, -665, -644, -623, -602, -580, -558, -535, -512, -489, -465, -441, -416, -392, -367, -342, -316, -291, -265, -239, -213, -187, -160, -134, -107, -80, -54, -27, 0, 27, 54, 80, 107, 134, 160, 187, 213, 239, 265, 291, 316, 342, 367, 392, 416, 441, 465, 489, 512, 535, 558, 580, 602, 623, 644, 665, 685, 705, 724, 743, 761, 779, 796, 812, 828, 844, 859, 873, 887, 900, 912, 924, 935, 946, 956, 965, 974, 982, 989, 996, 1002, 1007, 1011, 1015, 1018, 1021, 1023, 1024, 1024 };
static const WORD gsin[GSTEPS + 1] = { 0, 27, 54, 80, 107, 134, 160, 187, 213, 239, 265, 291, 316, 342, 367, 392, 416, 441, 465, 489, 512, 535, 558, 580, 602, 623, 644, 665, 685, 705, 724, 743, 761, 779, 796, 812, 828, 844, 859, 873, 887, 900, 912, 924, 935, 946, 956, 965, 974, 982, 989, 996, 1002, 1007, 1011, 1015, 1018, 1021, 1023, 1024, 1024, 1024, 1023, 1021, 1018, 1015, 1011, 1007, 1002, 996, 989, 982, 974, 965, 956, 946, 935, 924, 912, 900, 887, 873, 859, 844, 828, 812, 796, 779, 761, 743, 724, 705, 685, 665, 644, 623, 602, 580, 558, 535, 512, 489, 465, 441, 416, 392, 367, 342, 316, 291, 265, 239, 213, 187, 160, 134, 107, 80, 54, 27, 0 };

static UWORD pen(LONG p, UWORD dflt) { return p >= 0 ? (UWORD)p : dri->dri_Pens[dflt]; }

/* green, amber, red by how full something is */
static UWORD level_pen(ULONG pct)
{
    return pct < 70 ? pen(pgreen, FILLPEN) : pct < 90 ? pen(pamber, FILLPEN) : pen(pred, SHADOWPEN);
}

static void get_pens(void)
{
    struct ColorMap *cm = scr->ViewPort.ColorMap;
#define C32(c) ((ULONG)(c) * 0x01010101UL)
    pgreen = ObtainBestPen(cm, C32(0x3c), C32(0xb0), C32(0x4a), OBP_Precision, PRECISION_GUI, TAG_DONE);
    pamber = ObtainBestPen(cm, C32(0xf0), C32(0xa0), C32(0x20), OBP_Precision, PRECISION_GUI, TAG_DONE);
    pred   = ObtainBestPen(cm, C32(0xe0), C32(0x30), C32(0x30), OBP_Precision, PRECISION_GUI, TAG_DONE);
    ptrack = ObtainBestPen(cm, C32(0x70), C32(0x70), C32(0x78), OBP_Precision, PRECISION_GUI, TAG_DONE);
}

static void free_pens(void)
{
    struct ColorMap *cm = scr->ViewPort.ColorMap;
    if (pgreen >= 0) ReleasePen(cm, pgreen);
    if (pamber >= 0) ReleasePen(cm, pamber);
    if (pred >= 0) ReleasePen(cm, pred);
    if (ptrack >= 0) ReleasePen(cm, ptrack);
}

/* short sizes for a slim bar: 980K 9.9M 257M 1.9G 120G */
static void fmt_short(char *b, ULONG len, ULONG kb)
{
    if (kb < 1000)
        snprintf(b, len, "%ldK", (long)kb);
    else if (kb < 10 * 1024)
        snprintf(b, len, "%ld.%ldM", (long)(kb / 1024), (long)((kb % 1024) * 10 / 1024));
    else if (kb < 1000 * 1024)
        snprintf(b, len, "%ldM", (long)(kb / 1024));
    else if (kb < 10 * 1024 * 1024)
        snprintf(b, len, "%ld.%ldG", (long)(kb >> 20), (long)((kb & 0xfffff) * 10 >> 20));
    else
        snprintf(b, len, "%ldG", (long)(kb >> 20));
}

static void text(struct RastPort *rp, WORD x, WORD y, const char *s, UWORD p)
{
    SetAPen(rp, p);
    Move(rp, x, y + fb);
    Text(rp, (STRPTR)s, strlen(s));
}

static void text_right(struct RastPort *rp, WORD x2, WORD y, const char *s, UWORD p)
{
    text(rp, x2 - TextLength(rp, (STRPTR)s, strlen(s)), y, s, p);
}

static void text_centre(struct RastPort *rp, WORD y, const char *s, UWORD p)
{
    text(rp, ox + (cw - TextLength(rp, (STRPTR)s, strlen(s))) / 2, y, s, p);
}

/* cut s until it fits in maxw */
static void trunc_to(struct RastPort *rp, char *s, WORD maxw)
{
    int k = strlen(s);
    while (k > 1 && TextLength(rp, (STRPTR)s, k) > maxw)
        s[--k] = 0;
}

static void bevel(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h)
{
    SetAPen(rp, dri->dri_Pens[SHADOWPEN]);
    Move(rp, x, y + h - 1); Draw(rp, x, y); Draw(rp, x + w - 1, y);
    SetAPen(rp, dri->dri_Pens[SHINEPEN]);
    Draw(rp, x + w - 1, y + h - 1); Draw(rp, x + 1, y + h - 1);
}

static void bar(struct RastPort *rp, WORD y, ULONG part, ULONG whole, UWORD p)
{
    WORD f, w = cw;
    bevel(rp, ox, y, w, BAR_H);
    SetAPen(rp, pen(ptrack, BACKGROUNDPEN));
    RectFill(rp, ox + 1, y + 1, ox + w - 2, y + BAR_H - 2);
    f = whole ? (WORD)((double)part * (w - 2) / whole) : 0;
    if (f > w - 2) f = w - 2;
    if (f > 0) {
        SetAPen(rp, p);
        RectFill(rp, ox + 1, y + 1, ox + f, y + BAR_H - 2);
    }
}

static void graph(struct RastPort *rp, WORD y, struct Hist *h, ULONG whole, UWORD p)
{
    WORD gx, n, i0, w = cw;
    bevel(rp, ox, y, w, GRAPH_H);
    SetAPen(rp, pen(ptrack, BACKGROUNDPEN));
    RectFill(rp, ox + 1, y + 1, ox + w - 2, y + GRAPH_H - 2);
    n = w - 2 < (WORD)h->n ? w - 2 : (WORD)h->n;
    i0 = h->n - n;
    SetAPen(rp, p);
    for (gx = 0; gx < n; gx++) {
        ULONG v = h->v[i0 + gx];
        WORD t = whole ? (WORD)((double)(v > whole ? whole : v) * (GRAPH_H - 2) / whole) : 0;
        if (v && !t) t = 1;
        if (whole == 100)
            SetAPen(rp, level_pen(v));      /* each second in its own colour */
        if (t > 0)
            RectFill(rp, ox + w - 1 - n + gx, y + GRAPH_H - 1 - t, ox + w - 1 - n + gx, y + GRAPH_H - 2);
    }
}

static WORD gauge_r(void)
{
    WORD r = (cw - 2) / 2;
    return r > 34 ? 34 : r;
}

/* a half circle dial with a needle */
static void gauge(struct RastPort *rp, WORD y, ULONG part, ULONG whole, UWORD p)
{
    WORD r = gauge_r(), t = r / 4 < 4 ? 4 : r / 4, cx = ox + cw / 2, cy = y + r, i, at;
    UWORD tp = pen(ptrack, SHADOWPEN);
    at = whole ? (WORD)((double)(part > whole ? whole : part) * GSTEPS / whole) : 0;
    for (i = 0; i <= GSTEPS; i++) {
        SetAPen(rp, i <= at && part ? p : tp);
        Move(rp, cx + gcos[i] * (r - t) / 1024, cy - gsin[i] * (r - t) / 1024);
        Draw(rp, cx + gcos[i] * r / 1024, cy - gsin[i] * r / 1024);
    }
    /* ticks at a quarter, a half, three quarters */
    SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
    for (i = GSTEPS / 4; i < GSTEPS; i += GSTEPS / 4) {
        Move(rp, cx + gcos[i] * (r - t) / 1024, cy - gsin[i] * (r - t) / 1024);
        Draw(rp, cx + gcos[i] * r / 1024, cy - gsin[i] * r / 1024);
    }
    SetAPen(rp, dri->dri_Pens[TEXTPEN]);
    Move(rp, cx, cy);
    Draw(rp, cx + gcos[at] * (r - 2) / 1024, cy - gsin[at] * (r - 2) / 1024);
    RectFill(rp, cx - 1, cy - 1, cx + 1, cy);
}

/* one meter: a label and a value, and the bar, gauge or graph;
 * h = NULL: no history (disks), a bar in place of a graph */
static WORD meter(struct RastPort *rp, BOOL paint, WORD y, const char *label, const char *val,
                  ULONG part, ULONG whole, struct Hist *h, ULONG hwhole, UWORD p)
{
    char l[32];
    WORD vw = TextLength(rp, (STRPTR)val, strlen(val));
    strncpy(l, label, sizeof(l) - 1);
    l[sizeof(l) - 1] = 0;
    if (cfg.style == STYLE_GAUGES) {
        WORD r = gauge_r();
        char t[48];
        if (paint) {
            gauge(rp, y, part, whole, p);
            trunc_to(rp, l, cw - vw - TextLength(rp, (STRPTR)" ", 1));
            snprintf(t, sizeof(t), "%s %s", l, val);
            text_centre(rp, y + r + 2, t, dri->dri_Pens[TEXTPEN]);
        }
        return r + 2 + fh + 3;
    }
    if (paint) {
        trunc_to(rp, l, cw - vw - 3);
        text(rp, ox, y, l, dri->dri_Pens[TEXTPEN]);
        text_right(rp, ox + cw, y, val, dri->dri_Pens[TEXTPEN]);
    }
    if (cfg.style == STYLE_GRAPHS && h) {
        if (paint)
            graph(rp, y + fh + 1, h, hwhole, p);
        return fh + 1 + GRAPH_H + 3;
    }
    if (paint)
        bar(rp, y + fh + 1, part, whole, p);
    return fh + 1 + BAR_H + 3;
}

/* a line of text: s at the left, r at the right */
static WORD line(struct RastPort *rp, BOOL paint, WORD y, const char *s, const char *r, UWORD p)
{
    if (paint) {
        char l[48];
        WORD rw = r ? TextLength(rp, (STRPTR)r, strlen(r)) + 3 : 0;
        strncpy(l, s, sizeof(l) - 1);
        l[sizeof(l) - 1] = 0;
        trunc_to(rp, l, cw - rw);
        text(rp, ox, y, l, p);
        if (r)
            text_right(rp, ox + cw, y, r, dri->dri_Pens[TEXTPEN]);
    }
    return fh + 1;
}

static void signal_bars(struct RastPort *rp, WORD y, LONG dbm)
{
    /* -90 dBm = 0 bars, -50 dBm = 4 bars */
    int bars = (dbm + 90) / 10, k;
    WORD bx = ox + cw - 4 * 4;
    if (bars < 0) bars = 0;
    if (bars > 4) bars = 4;
    for (k = 0; k < 4; k++) {
        WORD bh = 3 + k * (fh - 4) / 3;
        SetAPen(rp, k < bars ? pen(pgreen, FILLPEN) : pen(ptrack, SHADOWPEN));
        RectFill(rp, bx + k * 4, y + fh - 1 - bh, bx + k * 4 + 2, y + fh - 1);
    }
}

/* draws the meters (paint) or only measures them; the height */
static WORD render(struct RastPort *rp, BOOL paint)
{
    UWORD *pens = dri->dri_Pens;
    WORD y = oy;
    char a[48];
    int i;

    SetFont(rp, font);
    SetDrMd(rp, JAM1);
    /* clock */
    {
        struct DateTime dt;
        char day[12], date[16], tm[12];
        DateStamp(&dt.dat_Stamp);
        dt.dat_Format = FORMAT_DOS;
        dt.dat_Flags = 0;
        dt.dat_StrDay = (STRPTR)day;
        dt.dat_StrDate = (STRPTR)date;
        dt.dat_StrTime = (STRPTR)tm;
        DateToStr(&dt);
        day[3] = 0;
        date[6] = 0;                /* 22-Dec */
        if (paint) {
            text_centre(rp, y, tm, pens[HIGHLIGHTTEXTPEN]);
            snprintf(a, sizeof(a), "%s %s", day, date);
            text_centre(rp, y + fh + 1, a, pens[TEXTPEN]);
        }
        y += 2 * (fh + 1) + 4;
    }
    if (cfg.cpu && cpuload >= 0) {
        snprintf(a, sizeof(a), "%d%%", cpuload);
        y += meter(rp, paint, y, "CPU", a, cpuload, 100, &hcpu, 100, level_pen(cpuload));
    }
    {
        ULONG cf = AvailMem(MEMF_CHIP) / 1024, ct = AvailMem(MEMF_CHIP | MEMF_TOTAL) / 1024;
        ULONG ff = AvailMem(MEMF_FAST) / 1024, ft = AvailMem(MEMF_FAST | MEMF_TOTAL) / 1024;
        if (ct) {
            fmt_short(a, sizeof(a), cf);
            y += meter(rp, paint, y, "Chip", a, ct - cf, ct, &hchip, 100, level_pen((ct - cf) * 100 / ct));
        }
        if (ft) {
            fmt_short(a, sizeof(a), ff);
            y += meter(rp, paint, y, "Fast", a, ft - ff, ft, &hfast, 100,
                       level_pen((ULONG)((double)(ft - ff) * 100 / ft)));
        }
    }
    if (cfg.disks) {
        y += 2;
        for (i = 0; i < nvols; i++) {
            struct Vol *v = &vols[i];
            ULONG pct = v->total ? (ULONG)((double)v->used * 100 / v->total) : 0;
            fmt_short(a, sizeof(a), v->total - v->used);
            y += meter(rp, paint, y, v->name, a, v->used, v->total, NULL, 0, level_pen(pct));
        }
    }
    if (cfg.net) {
        y += 2;
        if (!nifs)
            y += line(rp, paint, y, netmsg[0] ? netmsg : "Network...", NULL, pens[TEXTPEN]);
        for (i = 0; i < nifs; i++) {
            struct NetIf *f = &ifs[i];
            BOOL up = f->state == SM_Up || f->state == SM_Online;
            if (paint && f->wireless && f->signal && up)
                signal_bars(rp, y, f->signal);
            y += line(rp, paint, y, f->name, NULL, up ? pens[HIGHLIGHTTEXTPEN] : pens[TEXTPEN]);
            if (f->wireless && f->ssid[0] && up)
                y += line(rp, paint, y, f->ssid, NULL, pens[TEXTPEN]);
            y += line(rp, paint, y, up ? (f->addr[0] ? f->addr : "no address") : "offline", NULL, pens[TEXTPEN]);
            if (up && f->havebytes) {
                ULONG peak = hpeak(&f->hin, 1024);
                char o[16];
                fmt_rate(a, sizeof(a), f->ratein);
                y += meter(rp, paint, y, "In", a, f->ratein, peak, &f->hin, peak, pen(pgreen, FILLPEN));
                fmt_rate(o, sizeof(o), f->rateout);
                y += line(rp, paint, y, "Out", o, pens[TEXTPEN]);
            }
            y += 2;
        }
    }
    return y - oy;
}

static int rows_height(void)
{
    WORD sox = ox, soy = oy, scw = cw, h;
    ox = oy = 0;
    cw = cfg.width - 2 * PAD;
    h = render(&mrp, FALSE);
    ox = sox; oy = soy; cw = scw;
    return h;
}

/* drawn first in a bitmap of its own, then copied in one go: no flicker */
static struct BitMap *bb;
static struct RastPort brp;
static WORD bbw, bbh;

static BOOL back_buffer(WORD w, WORD h)
{
    if (bb && w <= bbw && h <= bbh)
        return TRUE;
    if (bb) {
        WaitBlit();
        FreeBitMap(bb);
    }
    if (w < bbw) w = bbw;
    if (h < bbh) h = bbh;
    bb = AllocBitMap(w, h + 32, GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH), BMF_MINPLANES,
                     scr->RastPort.BitMap);
    if (!bb) {
        bbw = bbh = 0;
        return FALSE;
    }
    bbw = w;
    bbh = h + 32;
    InitRastPort(&brp);
    brp.BitMap = bb;
    return TRUE;
}

static void draw(void)
{
    struct RastPort *rp;
    UWORD *pens;
    WORD fw, need;

    if (!win)
        return;
    pens = dri->dri_Pens;
    if (widget && win->Width <= HANDLE_W + 1) {
        /* Auto-Hide: only the edge of the bar */
        rp = win->RPort;
        SetAPen(rp, pen(ptrack, FILLPEN));
        RectFill(rp, 0, 0, win->Width - 1, win->Height - 1);
        bevel(rp, 0, 0, win->Width, win->Height);
        return;
    }
    /* the whole bar, as wide as it is when it is out */
    fw = widget ? cfg.width : win->Width;
    need = rows_height() + (widget ? 2 * PAD : win->BorderTop + win->BorderBottom + 4);
    if (need < win->Height)
        need = win->Height;
    if (!back_buffer(fw, need))
        return;
    rp = &brp;
    cw = cfg.width - 2 * PAD;
    ox = widget ? PAD : win->BorderLeft + PAD;
    oy = widget ? PAD : win->BorderTop + 2;
    SetAPen(rp, pens[BACKGROUNDPEN]);
    RectFill(rp, 0, 0, fw - 1, need - 1);
    render(rp, TRUE);
    if (widget) {
        /* a frame around the bar */
        SetAPen(rp, pens[SHINEPEN]);
        Move(rp, 0, win->Height - 1); Draw(rp, 0, 0); Draw(rp, fw - 1, 0);
        SetAPen(rp, pens[SHADOWPEN]);
        Draw(rp, fw - 1, win->Height - 1); Draw(rp, 0, win->Height - 1);
        /* while it slides, the right part of it */
        BltBitMapRastPort(bb, fw - win->Width > 0 ? fw - win->Width : 0, 0, win->RPort, 0, 0,
                          win->Width < fw ? win->Width : fw, win->Height, 0xc0);
    } else
        BltBitMapRastPort(bb, win->BorderLeft, win->BorderTop, win->RPort, win->BorderLeft, win->BorderTop,
                          win->Width - win->BorderLeft - win->BorderRight,
                          win->Height - win->BorderTop - win->BorderBottom, 0xc0);
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

/* the menu, made with plain Intuition structures: GadTools'
 * GetVisualInfo() was seen to hang here while the Zorro desktop runs */
#define NITEMS 8
enum { MI_BARS, MI_GAUGES, MI_GRAPHS, MI_AUTOHIDE, MI_ONLINE, MI_OFFLINE, MI_ABOUT, MI_QUIT };
static const char *itemtext[NITEMS] = { "Bars", "Gauges", "Graphs", "Auto-Hide",
                                        "Network Online", "Network Offline", "About...", "Quit" };
static struct Menu menu0;
static struct MenuItem items[NITEMS];
static struct IntuiText itexts[NITEMS];

static struct Menu *make_menus(void)
{
    struct RastPort rp;
    WORD w = 0, h = scr->RastPort.TxHeight + 2, i, y = 0;
    WORD cmdw = scr->RastPort.TxHeight * 2 + 4;     /* room for Amiga-Q */
    WORD chk = dri->dri_CheckMark ? dri->dri_CheckMark->Width + 2 : 18;
    InitRastPort(&rp);
    SetFont(&rp, font);
    for (i = 0; i < NITEMS; i++) {
        WORD l = TextLength(&rp, (STRPTR)itemtext[i], strlen(itemtext[i]));
        if (l > w) w = l;
    }
    w += chk + 8 + cmdw;
    for (i = 0; i < NITEMS; i++) {
        struct IntuiText *t = &itexts[i];
        struct MenuItem *m = &items[i];
        t->FrontPen = dri->dri_Pens[BARDETAILPEN];
        t->BackPen = dri->dri_Pens[BARBLOCKPEN];
        t->DrawMode = JAM1;
        t->LeftEdge = chk;
        t->TopEdge = 1;
        t->ITextFont = scr->Font;
        t->IText = (UBYTE *)itemtext[i];
        if (i == MI_AUTOHIDE || i == MI_ONLINE || i == MI_ABOUT)
            y += 4;                                 /* gaps between the groups */
        m->NextItem = i < NITEMS - 1 ? &items[i + 1] : NULL;
        m->LeftEdge = 0;
        m->TopEdge = y;
        m->Width = w;
        m->Height = h;
        m->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
        if (i <= MI_GRAPHS) {
            m->Flags |= CHECKIT | (i == cfg.style ? CHECKED : 0);
            m->MutualExclude = 7 & ~(1 << i);
        }
        if (i == MI_AUTOHIDE)
            m->Flags |= CHECKIT | MENUTOGGLE | (cfg.autohide ? CHECKED : 0);
        if (i == MI_QUIT) {
            m->Flags |= COMMSEQ;
            m->Command = 'Q';
        }
        m->ItemFill = t;
        y += h;
    }
    menu0.NextMenu = NULL;
    menu0.LeftEdge = 4;
    menu0.TopEdge = 0;
    menu0.Width = TextLength(&rp, (STRPTR)"ZorroMeter", 10) + 12;
    menu0.Height = scr->BarHeight;
    menu0.Flags = MENUENABLED;
    menu0.MenuName = (BYTE *)"ZorroMeter";
    menu0.FirstItem = &items[0];
    return &menu0;
}

static WORD savex = -1, savey = -1;

/* the Zorro desktop window on our screen, if it is open */
static struct Window *zorro_desktop(void)
{
    struct Window *w;
    ULONG lk = LockIBase(0);
    for (w = scr->FirstWindow; w; w = w->NextWindow)
        if ((w->Flags & WFLG_BACKDROP) && w->ScreenTitle &&
            !strncmp((char *)w->ScreenTitle, "Zorro ", 6) && strstr((char *)w->ScreenTitle, "Desktop"))
            break;
    UnlockIBase(lk);
    return w;
}

/* is our window behind the Zorro desktop (it opened after us)? */
static BOOL hidden_by_desktop(void)
{
    struct Window *d = zorro_desktop();
    struct Layer *l;
    BOOL behind = FALSE;
    if (!d || !win)
        return FALSE;
    LockLayerInfo(&scr->LayerInfo);
    for (l = scr->LayerInfo.top_layer; l; l = l->back) {
        if (l == win->WLayer) break;
        if (l == d->WLayer) { behind = TRUE; break; }
    }
    UnlockLayerInfo(&scr->LayerInfo);
    return behind;
}

static void close_win(void)
{
    if (!win)
        return;
    savex = win->LeftEdge;
    savey = win->TopEdge;
    ClearMenuStrip(win);
    CloseWindow(win);
    win = NULL;
}

static BOOL open_win(void)
{
    WORD h, wdt = cfg.width;
    widget = cfg.mode == 2 || (cfg.mode == 0 && zorro_desktop());
    h = rows_height() + (widget ? 2 * PAD : 0);
    collapsed = FALSE;
    if (savex < 0 || savey < 0) {
        /* docked at the right edge, under the title bar */
        savex = scr->Width - wdt - (widget ? 0 : 24);
        savey = scr->BarHeight + 1;
    }
    if (widget && cfg.autohide)
        savex = scr->Width - wdt;
    if (widget && savey + h > scr->Height)
        savey = scr->Height - h;
    if (savey < scr->BarHeight + 1)
        savey = scr->BarHeight + 1;
    if (savex + wdt > scr->Width) savex = scr->Width - wdt;
    if (savex < 0) savex = 0;
    if (widget)
        win = OpenWindowTags(NULL,
            WA_PubScreen, (ULONG)scr,
            WA_Left, savex, WA_Top, savey,
            WA_Width, wdt, WA_Height, h,
            WA_Borderless, TRUE,
            WA_Backdrop, TRUE,
            WA_SmartRefresh, TRUE,
            WA_ReportMouse, TRUE,
            WA_NewLookMenus, TRUE,
            WA_ScreenTitle, (ULONG)"ZorroMeter " VERSION,
            WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_MENUPICK | IDCMP_REFRESHWINDOW |
                      IDCMP_VANILLAKEY | IDCMP_NEWSIZE,
            TAG_DONE);
    else
        win = OpenWindowTags(NULL,
            WA_PubScreen, (ULONG)scr,
            WA_Left, savex, WA_Top, savey,
            WA_InnerWidth, wdt, WA_InnerHeight, h + 2,
            WA_Title, (ULONG)"Meter",
            WA_ScreenTitle, (ULONG)"ZorroMeter " VERSION,
            WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
            WA_SmartRefresh, TRUE,
            WA_NewLookMenus, TRUE,
            WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_MENUPICK | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY |
                      IDCMP_MOUSEBUTTONS,
            TAG_DONE);
    if (!win)
        return FALSE;
    /* a backdrop window opens behind the others, the Zorro desktop too */
    if (widget)
        WindowToFront(win);
    if (menus)
        SetMenuStrip(win, menus);
    draw();
    return TRUE;
}

/* the height follows the number of disks and interfaces */
static void fit(void)
{
    WORD want;
    if (!win)
        return;
    want = rows_height() + (widget ? 2 * PAD : win->BorderTop + win->BorderBottom + 2);
    if (want != win->Height) {
        WORD top = win->TopEdge;
        if (top + want > scr->Height)
            top = scr->Height - want;
        if (top < scr->BarHeight + 1)
            top = scr->BarHeight + 1;
        ChangeWindowBox(win, win->LeftEdge, top, win->Width, want);
    }
}

/* Auto-Hide: the bar slides out of the right edge, or back into it */
static void slide(BOOL out)
{
    WORD from = win->Width, to = out ? cfg.width : HANDLE_W, s, top = win->TopEdge, h = win->Height;
    for (s = 1; s <= 4; s++) {
        WORD w = from + (to - from) * s / 4;
        ChangeWindowBox(win, scr->Width - w, top, w, h);
        Delay(1);
        draw();
    }
    collapsed = !out;
}

/* called five times a second with Auto-Hide on */
static void hover(void)
{
    static int away;
    WORD mx = scr->MouseX, my = scr->MouseY;
    BOOL in = mx >= win->LeftEdge && mx < win->LeftEdge + win->Width &&
              my >= win->TopEdge && my < win->TopEdge + win->Height;
    if (collapsed) {
        if (in) {
            slide(TRUE);
            away = 0;
        }
    } else if (in)
        away = 0;
    else if (++away >= 6) {             /* a little more than a second */
        slide(FALSE);
        away = 0;
    }
}

static void about(void)
{
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"ZorroMeter",
        (UBYTE *)"ZorroMeter " VERSION "\nPart of Zorro by DeltaSoft\n\n"
                 "CPU: %s\nNetwork: %s",
        (UBYTE *)"OK" };
    char c[40];
    snprintf(c, sizeof(c), "%s", cfg.cpu ? "measured (CPU=NO turns it off)" : "off");
    EasyRequest(win, &es, NULL, (ULONG)c,
                (ULONG)(!SocketBase ? "no TCP/IP stack" : roadshow ? "Roadshow" : "bsdsocket.library"));
}

/* ------------------------------------------------------------------ */
/* settings                                                            */

static void apply_tt(const char *k, const char *v)
{
    if (!Stricmp((STRPTR)k, (STRPTR)"CPU")) cfg.cpu = Stricmp((STRPTR)v, (STRPTR)"NO") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"NET")) cfg.net = Stricmp((STRPTR)v, (STRPTR)"NO") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"DISKS")) cfg.disks = Stricmp((STRPTR)v, (STRPTR)"NO") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"WIDTH")) { int w = atoi(v); if (w >= 60 && w <= 600) cfg.width = w; }
    else if (!Stricmp((STRPTR)k, (STRPTR)"STYLE"))
        cfg.style = !Stricmp((STRPTR)v, (STRPTR)"GAUGES") ? STYLE_GAUGES :
                    !Stricmp((STRPTR)v, (STRPTR)"GRAPHS") ? STYLE_GRAPHS : STYLE_BARS;
    else if (!Stricmp((STRPTR)k, (STRPTR)"AUTOHIDE")) cfg.autohide = Stricmp((STRPTR)v, (STRPTR)"NO") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"MODE"))
        cfg.mode = !Stricmp((STRPTR)v, (STRPTR)"WINDOW") ? 1 : !Stricmp((STRPTR)v, (STRPTR)"WIDGET") ? 2 : 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"NETUP")) strncpy(cfg.netup, v, sizeof(cfg.netup) - 1);
    else if (!Stricmp((STRPTR)k, (STRPTR)"NETDOWN")) strncpy(cfg.netdown, v, sizeof(cfg.netdown) - 1);
    else if (!Stricmp((STRPTR)k, (STRPTR)"LEFT")) savex = atoi(v);
    else if (!Stricmp((STRPTR)k, (STRPTR)"TOP")) savey = atoi(v);
}

static void read_tooltypes(struct WBStartup *wbs)
{
    struct DiskObject *dob;
    BPTR old;
    if (!wbs || !wbs->sm_NumArgs)
        return;
    old = CurrentDir(wbs->sm_ArgList[0].wa_Lock);
    if ((dob = GetDiskObject((STRPTR)wbs->sm_ArgList[0].wa_Name))) {
        STRPTR *tt;
        for (tt = (STRPTR *)dob->do_ToolTypes; tt && *tt; tt++) {
            char k[24], *eq = strchr((char *)*tt, '=');
            int l;
            if (!eq || (*tt)[0] == '(')
                continue;
            l = eq - (char *)*tt < 23 ? eq - (char *)*tt : 23;
            memcpy(k, *tt, l);
            k[l] = 0;
            apply_tt(k, eq + 1);
        }
        FreeDiskObject(dob);
    }
    CurrentDir(old);
}

static void read_args(void)
{
    static LONG a[11];
    struct RDArgs *rd = ReadArgs((STRPTR)"CPU/K,NET/K,DISKS/K,WIDTH/K,MODE/K,NETUP/K,NETDOWN/K,LEFT/K,TOP/K,"
                                 "STYLE/K,AUTOHIDE/K", a, NULL);
    static const char *k[] = { "CPU", "NET", "DISKS", "WIDTH", "MODE", "NETUP", "NETDOWN", "LEFT", "TOP",
                               "STYLE", "AUTOHIDE" };
    int i;
    if (!rd)
        return;
    for (i = 0; i < 11; i++)
        if (a[i])
            apply_tt(k[i], (char *)a[i]);
    FreeArgs(rd);
}

/* the position, the style and Auto-Hide, kept in ENVARC:ZorroMeter.prefs
 * ("2 x y style autohide"); what is set from the menu wins over the
 * tool types */
static void load_pos(void)
{
    char buf[64];
    if (GetVar((STRPTR)"ZorroMeter.prefs", (STRPTR)buf, sizeof(buf), GVF_GLOBAL_ONLY) > 0) {
        long v, x, y, st, ah;
        if (sscanf(buf, "%ld %ld %ld %ld %ld", &v, &x, &y, &st, &ah) == 5 && v == 2) {
            savex = x;
            savey = y;
            if (st >= STYLE_BARS && st <= STYLE_GRAPHS)
                cfg.style = st;
            cfg.autohide = ah != 0;
        }
    }
}

static void save_pos(void)
{
    char buf[48];
    if (!win)
        return;
    snprintf(buf, sizeof(buf), "2 %ld %ld %ld %ld", (long)(collapsed ? scr->Width - cfg.width : win->LeftEdge),
             (long)win->TopEdge, (long)cfg.style, (long)cfg.autohide);
    SetVar((STRPTR)"ZorroMeter.prefs", (STRPTR)buf, -1, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
}

/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    struct MsgPort *tport;
    struct timerequest *treq;
    struct timeval last, now;
    BOOL run = TRUE, dragging = FALSE;
    WORD dx = 0, dy = 0;
    ULONG ticks = 0, acc = 0;

    TR("main");
    if (FindPort((STRPTR)"ZorroMeter")) {
        /* already running: nothing to do */
        return 0;
    }
    if (argc == 0)
        read_tooltypes((struct WBStartup *)argv);
    else
        read_args();
    load_pos();

    TR("args");
    if (!(scr = LockPubScreen(NULL)))
        return 20;
    TR("screen");
    dri = GetScreenDrawInfo(scr);
    TR("dri");
    if (!(font = OpenFont(scr->Font)))
        font = GfxBase->DefaultFont, ownfont = FALSE;
    TR("font");
    fh = font->tf_YSize;
    fb = font->tf_Baseline;
    InitRastPort(&mrp);
    SetFont(&mrp, font);
    get_pens();
    TR("pens");
    menus = make_menus();

    TR("menus");
    tport = CreateMsgPort();
    treq = (struct timerequest *)CreateIORequest(tport, sizeof(struct timerequest));
    if (!tport || !treq || OpenDevice((STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)treq, 0)) {
        if (treq) DeleteIORequest((struct IORequest *)treq);
        if (tport) DeleteMsgPort(tport);
        UnlockPubScreen(NULL, scr);
        return 20;
    }
    TimerBase = treq->tr_node.io_Device;
    {
        struct MsgPort *named = CreateMsgPort();   /* marks that we run */
        if (named) {
            named->mp_Node.ln_Name = (char *)"ZorroMeter";
            named->mp_Node.ln_Pri = -128;
            AddPort(named);
        }
        TR("start");
        if (cfg.cpu && !cpu_start())
            cfg.cpu = FALSE;
        TR("cpu done");
        if (cfg.disks)
            read_disks();
        TR("disks");
        if (cfg.net)
            read_net(0, TRUE);
        TR("net");

        /* at startup the Zorro desktop may still be coming: wait for it
         * a little, so that we do not end up behind it */
        if (cfg.mode == 0 && !zorro_desktop() && FindPort((STRPTR)"ZORRO")) {
            int i;
            for (i = 0; i < 20 && !zorro_desktop(); i++)
                Delay(25);
        }
        TR("before open");

        if (!open_win())
            run = FALSE;

        TR("opened");
        GetSysTime(&last);
        treq->tr_node.io_Command = TR_ADDREQUEST;
        treq->tr_time.tv_secs = 0;
        treq->tr_time.tv_micro = TICK_US;
        SendIO((struct IORequest *)treq);

        while (run) {
            ULONG sig = Wait((1UL << tport->mp_SigBit) | (win ? 1UL << win->UserPort->mp_SigBit : 0) |
                             SIGBREAKF_CTRL_C);
            if (sig & SIGBREAKF_CTRL_C)
                break;
            if (sig & (1UL << tport->mp_SigBit)) {
                ULONG dt;
                WaitIO((struct IORequest *)treq);
                GetSysTime(&now);
                acc += (now.tv_secs - last.tv_secs) * 1000000 + now.tv_micro - last.tv_micro;
                last = now;
                if (acc >= 1000000 - TICK_US / 2) {
                    /* once a second: the meters */
                    dt = acc;
                    acc = 0;
                    ticks++;
                    if (cfg.cpu)
                        cpu_sample(dt);
                    {
                        ULONG cf = AvailMem(MEMF_CHIP), ct = AvailMem(MEMF_CHIP | MEMF_TOTAL);
                        ULONG ff = AvailMem(MEMF_FAST), ft = AvailMem(MEMF_FAST | MEMF_TOTAL);
                        if (ct) hpush(&hchip, (ULONG)((double)(ct - cf) * 100 / ct));
                        if (ft) hpush(&hfast, (ULONG)((double)(ft - ff) * 100 / ft));
                    }
                    if (cfg.disks && ticks % 10 == 0)
                        read_disks();
                    if (cfg.net)
                        read_net(dt, ticks % 5 == 0);
                    /* the Zorro desktop came or went: widget or window */
                    if (cfg.mode == 0 && win && !dragging) {
                        BOOL d = zorro_desktop() != NULL;
                        if (d != widget) {
                            close_win();
                            savex = savey = -1;
                            if (!open_win())
                                break;
                        } else if (widget && hidden_by_desktop())
                            WindowToFront(win);
                    }
                    fit();
                    if (!collapsed)
                        draw();
                }
                if (win && widget && cfg.autohide && !dragging)
                    hover();
                treq->tr_node.io_Command = TR_ADDREQUEST;
                treq->tr_time.tv_secs = 0;
                treq->tr_time.tv_micro = TICK_US;
                SendIO((struct IORequest *)treq);
            }
            if (win) {
                struct IntuiMessage *m;
                while (win && (m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
                    ULONG cl = m->Class;
                    UWORD code = m->Code;
                    WORD mx = m->MouseX, my = m->MouseY;
                    ReplyMsg((struct Message *)m);
                    switch (cl) {
                    case IDCMP_CLOSEWINDOW:
                        run = FALSE;
                        break;
                    case IDCMP_VANILLAKEY:
                        if (code == 27 || code == 'q')
                            run = FALSE;
                        break;
                    case IDCMP_REFRESHWINDOW:
                        BeginRefresh(win);
                        EndRefresh(win, TRUE);
                        draw();
                        break;
                    case IDCMP_NEWSIZE:
                        draw();
                        break;
                    case IDCMP_MOUSEBUTTONS:
                        if (widget && code == SELECTDOWN) {
                            dragging = TRUE;
                            dx = mx;
                            dy = my;
                        } else if (code == SELECTUP && dragging) {
                            dragging = FALSE;
                            /* near the right edge: docked again */
                            if (win->LeftEdge + win->Width > scr->Width - 16 &&
                                win->LeftEdge + win->Width != scr->Width)
                                MoveWindow(win, scr->Width - win->Width - win->LeftEdge, 0);
                            save_pos();
                        } else if (!widget && code == SELECTUP)
                            save_pos();
                        break;
                    case IDCMP_MOUSEMOVE:
                        if (dragging) {
                            WORD nx = win->LeftEdge + mx - dx, ny = win->TopEdge + my - dy;
                            if (cfg.autohide)
                                nx = win->LeftEdge;     /* stays at the edge */
                            if (nx < 0) nx = 0;
                            if (ny < scr->BarHeight + 1) ny = scr->BarHeight + 1;
                            if (nx + win->Width > scr->Width) nx = scr->Width - win->Width;
                            if (ny + win->Height > scr->Height) ny = scr->Height - win->Height;
                            MoveWindow(win, nx - win->LeftEdge, ny - win->TopEdge);
                        }
                        break;
                    case IDCMP_MENUPICK: {
                        UWORD mc = code;
                        while (mc != MENUNULL && win) {
                            struct MenuItem *it = ItemAddress(menus, mc);
                            LONG id = it ? (LONG)ITEMNUM(mc) : -1;
                            if (id >= MI_BARS && id <= MI_GRAPHS) {
                                cfg.style = id;
                                fit();
                                draw();
                                save_pos();
                            } else if (id == MI_AUTOHIDE) {
                                cfg.autohide = (it->Flags & CHECKED) != 0;
                                if (widget) {
                                    if (cfg.autohide && win->LeftEdge + win->Width != scr->Width)
                                        MoveWindow(win, scr->Width - win->Width - win->LeftEdge, 0);
                                    else if (!cfg.autohide && collapsed)
                                        slide(TRUE);
                                }
                                save_pos();
                            } else if (id == MI_ONLINE) net_command(TRUE);
                            else if (id == MI_OFFLINE) net_command(FALSE);
                            else if (id == MI_ABOUT) about();
                            else if (id == MI_QUIT) run = FALSE;
                            mc = it ? it->NextSelect : MENUNULL;
                        }
                        break;
                    }
                    }
                }
            }
        }
        if (!CheckIO((struct IORequest *)treq))
            AbortIO((struct IORequest *)treq);
        WaitIO((struct IORequest *)treq);
        if (win && !widget)
            save_pos();
        close_win();
        cpu_stop();
        if (named) {
            RemPort(named);
            named->mp_Node.ln_Name = NULL;
            DeleteMsgPort(named);
        }
    }
    CloseDevice((struct IORequest *)treq);
    DeleteIORequest((struct IORequest *)treq);
    DeleteMsgPort(tport);
    if (SocketBase)
        CloseLibrary(SocketBase);
    if (font && ownfont) CloseFont(font);
    if (bb) {
        WaitBlit();
        FreeBitMap(bb);
    }
    free_pens();
    if (dri) FreeScreenDrawInfo(scr, dri);
    UnlockPubScreen(NULL, scr);
    return 0;
}
