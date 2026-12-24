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
 * CPU: a software interrupt looks some 140 times a second, at uneven
 * times, whether a task is running or all of them wait; the load is the
 * part of the looks that found one. The CPU still sleeps in between, so
 * a laptop with an emulator set to idle (FS-UAE cpu_idle) stays cool.
 *
 * Network: any bsdsocket.library stack. With Roadshow each interface
 * shows its address, state and traffic, whatever the card (A2065,
 * X-Surf, Plipbox, PPP, genet.device or wifipi.device on a PiStorm);
 * with other stacks the address of the machine. A wireless SANA-II
 * device (wifipi.device, prism2.device ...) also shows its network name
 * and signal; it is asked only when it lists those commands.
 *
 * Tool types / arguments: CPU=NO, NET=NO, DISKS=NO, WIDTH=<pixels>,
 * MODE=AUTO|WINDOW|WIDGET, STYLE=BARS|GAUGES|GRAPHS, AUTOHIDE=YES,
 * ORDER=KWCHFDNSM (Clock Weather CPU cHip Fast Disks Network System Music; a small
 * letter hides it), CLOCK=DIGITAL|ANALOG, WEATHER=<town or lat,lon>,
 * FORECAST=NO, ALERTS=NO, TEMP=C|F, NETUP="command", NETDOWN="command" (%i = the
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
#include <libraries/gadtools.h>
#include <proto/gadtools.h>
#include "../visinfo.h"
#include <clib/alib_protos.h>
#include <libraries/bsdsocket.h>
#include <proto/bsdsocket.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <dos/datetime.h>
#include <graphics/gfxbase.h>
#include <exec/resident.h>
#include <rexx/storage.h>
#include <rexx/rxslib.h>
#include <proto/rexxsyslib.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define VERSION "0.93"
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
const char zm_version[] = "$VER: ZorroMeter " VERSION " (24.12.2026)";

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
    BOOL unused0, unused1, unused2;
    int  width;
    int  mode;                  /* 0 auto, 1 window, 2 widget */
    char netup[128], netdown[128];
    int  style;                 /* STYLE_BARS ... */
    BOOL autohide;
    int  clock;                 /* 0 digital, 1 analog */
    char place[48];             /* for the weather: a town, or "lat,lon" */
    BOOL fahrenheit;
} cfg = { TRUE, TRUE, TRUE, 100, 0,
          "C:ConfigureNetInterface %i ONLINE", "C:ConfigureNetInterface %i OFFLINE",
          0, FALSE, 0, "", FALSE };

/* the meters, in the order they are shown; each can be hidden */
enum { IT_CLOCK, IT_WEATHER, IT_CPU, IT_CHIP, IT_FAST, IT_DISKS, IT_NET, IT_SYSTEM, IT_MUSIC, NIT };
static const char itemkey[NIT + 1] = "KWCHFDNSM";
static const char *itemname[NIT] = { "Clock", "Weather", "CPU", "Chip memory", "Fast memory",
                                     "Disks", "Network", "System", "Now playing" };
#define STYLE_RINGS  3

/* a widget: a bar of meters of its own; there can be a few */
#define MAXWG 8
struct Widget {
    struct Window *w_win;
    BOOL w_collapsed;           /* Auto-Hide: only the edge shows */
    BOOL dragging;
    WORD dx, dy, away;
    WORD w_x, w_y;              /* where it goes */
    int width;
    BOOL autohide;
    UBYTE w_order[NIT];         /* the meters, top to bottom */
    BOOL w_shown[NIT];
    UBYTE style[NIT];           /* by meter: STYLE_...; the clock 0 digital, 1 analog, 2 big;
                                 * the weather 0 with the next days, 1 without;
                                 * the system and the music 0 all of it, 1 in short */
    UBYTE theme;                /* its colours: TH_... */
    BOOL round;                 /* round corners */
    BYTE reshape;               /* ticks until it opens again, for its corners */
    WORD mx0, my0;              /* where a drag began */
    WORD btx, bty, btw, bth;    /* the music buttons: the first one; btw 0 = none */
    WORD nety0, nety1;          /* where the network is; a double-click opens ZorroNet */
    ULONG clsecs, clmicros;     /* the last click, for the double-click */
};
static struct Widget wgs[MAXWG];
static int nwg = 1;
static struct Widget *W = &wgs[0];     /* the one being worked on */
#define win       (W->w_win)
#define collapsed (W->w_collapsed)
#define order     (W->w_order)
#define shown     (W->w_shown)
#define savex     (W->w_x)
#define savey     (W->w_y)

static void init_widget(struct Widget *w)
{
    static const BOOL dshown[NIT] = { TRUE, FALSE, TRUE, TRUE, TRUE, TRUE, TRUE, FALSE, FALSE };
    int i;
    memset(w, 0, sizeof(*w));
    w->width = 100;
    w->w_x = w->w_y = -1;
    w->round = TRUE;
    for (i = 0; i < NIT; i++) {
        w->w_order[i] = i;
        w->w_shown[i] = dshown[i];
    }
}

static BOOL anyshow(int it)
{
    int i;
    for (i = 0; i < nwg; i++)
        if (wgs[i].w_shown[it])
            return TRUE;
    return FALSE;
}

/* the same look for all the meters of this widget */
static void set_all_styles(int st)
{
    int i;
    for (i = 0; i < NIT; i++)
        if (i != IT_CLOCK && i != IT_WEATHER && i != IT_SYSTEM && i != IT_MUSIC)
            W->style[i] = st;
}

/* ORDER=KWCHFDNSM: the letters in order, a small letter is hidden */
static void parse_order(const char *o)
{
    UBYTE n = 0, i, k;
    BOOL seen[NIT];
    memset(seen, 0, sizeof(seen));
    for (; *o && n < NIT; o++) {
        char c = *o >= 'a' && *o <= 'z' ? *o - 32 : *o;
        for (k = 0; k < NIT; k++)
            if (itemkey[k] == c && !seen[k]) {
                seen[k] = TRUE;
                order[n++] = k;
                shown[k] = *o == c;
            }
    }
    for (i = 0; i < NIT; i++)       /* the ones left out go at the end */
        if (!seen[i])
            order[n++] = i;
}

static void order_string(char *o)
{
    UBYTE i;
    for (i = 0; i < NIT; i++)
        o[i] = shown[order[i]] ? itemkey[order[i]] : itemkey[order[i]] + 32;
    o[NIT] = 0;
}

/* alerts: a small message when something crosses its limit */
enum { AL_MEM, AL_DISK, AL_NET, AL_RAIN, NAL };
static struct { BOOL on; WORD limit; } al[NAL] = { { TRUE, 90 }, { TRUE, 90 }, { TRUE, 0 }, { FALSE, 60 } };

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
static struct Menu *menus;
static struct TextFont *font;
static BOOL ownfont = TRUE;
static BOOL widget;
static WORD fh, fb;             /* font height, baseline */

/* CPU */
static struct timerequest *cpureq;      /* not NULL: the CPU is watched */
static struct MsgPort cpuport;          /* PA_SOFTINT: replies call cpu_look */
static struct Interrupt cpuint;
static volatile ULONG cpulooks, cpubusy;
static volatile BOOL cpurun, cpustopped;
static struct Hist hcpu, hchip, hfast;
static int cpuload = -1;

/* disks */
struct Vol { char name[32]; ULONG total, used, bpb; BOOL ok; BOOL full; /* always full: no alert */ };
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
#include "../net/stack.h"
static TcpStack stack;
static BOOL roadshow;           /* Roadshow or one with the same calls */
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
/* CPU: looks at what runs, from a software interrupt                  */

static void cpu_next(void)
{
    static ULONG rnd = 12345;
    /* uneven steps of 5 to 9 ms: tasks that wake with the vertical blank
     * or with a timer are not always seen, or always missed. Before a
     * 68040 every look is dear: 16 to 32 ms there (it was 9% of a 68020) */
    rnd = rnd * 1103515245 + 12345;
    cpureq->tr_node.io_Command = TR_ADDREQUEST;
    cpureq->tr_time.tv_secs = 0;
    cpureq->tr_time.tv_micro = SysBase->AttnFlags & AFF_68040 ? 5000 + ((rnd >> 16) & 4095)
                                                              : 16000 + ((rnd >> 16) & 16383);
    BeginIO((struct IORequest *)cpureq);
}

/* the timer request came back. While every task waits, exec leaves
 * ThisTask at the last one that ran, but its state is no longer TS_RUN.
 * A task at -127 or less only fills the idle time (other CPU meters). */
static void cpu_look(void)
{
    struct Task *t;
    if (!GetMsg(&cpuport))
        return;
    t = SysBase->ThisTask;
    cpulooks++;
    if (t && t->tc_State == TS_RUN && t->tc_Node.ln_Pri > -127)
        cpubusy++;
    if (cpurun)
        cpu_next();
    else
        cpustopped = TRUE;
}

static BOOL cpu_start(void)
{
    if (cpureq)
        return TRUE;
    cpuint.is_Node.ln_Type = NT_INTERRUPT;
    cpuint.is_Node.ln_Pri = 0;
    cpuint.is_Node.ln_Name = (char *)"ZorroMeter CPU";
    cpuint.is_Data = NULL;
    cpuint.is_Code = (void (*)())cpu_look;
    memset(&cpuport, 0, sizeof(cpuport));
    cpuport.mp_Node.ln_Type = NT_MSGPORT;
    cpuport.mp_Flags = PA_SOFTINT;
    cpuport.mp_SigTask = (APTR)&cpuint;
    NewList(&cpuport.mp_MsgList);
    if (!(cpureq = (struct timerequest *)CreateIORequest(&cpuport, sizeof(struct timerequest))))
        return FALSE;
    if (OpenDevice((STRPTR)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)cpureq, 0)) {
        DeleteIORequest((struct IORequest *)cpureq);
        cpureq = NULL;
        return FALSE;
    }
    cpulooks = cpubusy = 0;
    cpustopped = FALSE;
    cpurun = TRUE;
    cpu_next();
    return TRUE;
}

static void cpu_stop(void)
{
    if (!cpureq)
        return;
    cpurun = FALSE;
    while (!cpustopped)         /* the last request comes within 33 ms */
        Delay(1);
    CloseDevice((struct IORequest *)cpureq);
    DeleteIORequest((struct IORequest *)cpureq);
    cpureq = NULL;
    cpuload = -1;
}

/* once a second */
static void cpu_sample(void)
{
    ULONG n, b;
    Disable();
    n = cpulooks;
    b = cpubusy;
    cpulooks = cpubusy = 0;
    Enable();
    if (!n)
        return;
    cpuload = (int)((b * 100 + n / 2) / n);
    hpush(&hcpu, cpuload);
}

/* ------------------------------------------------------------------ */
/* disks                                                               */

static void read_disks(void)
{
    struct DosList *dl;
    char names[MAXVOL][32];
    struct MsgPort *port[MAXVOL];
    static struct MsgPort *ram;
    int n = 0, i;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin = me->pr_WindowPtr;
    static struct InfoData id __attribute__((aligned(4)));

    if (!ram)
        ram = DeviceProc((STRPTR)"RAM:");
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES)) && n < MAXVOL) {
        UBYTE *b = BADDR(dl->dol_Name);
        int l;
        if (!dl->dol_Task || !b)
            continue;
        l = b[0] > 30 ? 30 : b[0];
        memcpy(names[n], b + 1, l);
        names[n][l] = 0;
        port[n] = dl->dol_Task;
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
                /* the RAM disk and CDs always look full; floppies are small */
                v->full = port[i] == ram || id.id_DiskState == ID_WRITE_PROTECTED || v->total < 2048;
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
        getsockname(s, (struct sockaddr *)&a, &al) == 0 && a.sin_addr.s_addr &&
        (a.sin_addr.s_addr >> 24) != 127) {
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
    if (!SocketBase) {
        /* on the disk it is looked for now and then, not every second; and
         * not at all when only the alert wants it */
        static ULONG tries;
        BOOL there;
        Forbid();
        there = FindName(&SysBase->LibList, (STRPTR)"bsdsocket.library") != NULL;
        Permit();
        if (there || (anyshow(IT_NET) && tries++ % 30 == 0))
            SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 3);
        if (!SocketBase) {
            nifs = 0;
            strcpy(netmsg, "No TCP/IP stack");
            return;
        }
    }
    if (stack.kind == TS_NONE)
        stack_ident(SocketBase, &stack);
    roadshow = stack.api;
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
/* weather, from open-meteo.com (no key, plain HTTP), fetched by a
 * process of its own so that a slow network never stops the meters */

#define NFDAY 3
struct FDay {                   /* a day of the forecast */
    UBYTE wday;                 /* 0 Sunday */
    WORD code;
    WORD hi, lo;                /* whole degrees */
};
struct Weather {
    BOOL ok;
    char err[32];
    char name[32];              /* the town as open-meteo knows it */
    char lat[16], lon[16];
    char forplace[48];          /* lat/lon are for this place */
    WORD temp10;                /* tenths of a degree */
    WORD code;                  /* WMO weather code */
    WORD wind, hum;
    BOOL fahrenheit;
    BOOL night;
    WORD ndays;                 /* the next days, from tomorrow */
    struct FDay day[NFDAY];
    WORD rain[4];               /* chance of rain, this hour and the next three */
};
static struct Weather wx;       /* what is shown */
static struct Weather wnew;     /* what the process fills in */
static struct Process *wproc;
static struct Task *maintask;
static BYTE wsig = -1;
static char wplace[48];         /* the place, as the process got it */
static BOOL wfahr;

/* the HTTP GET of path at host, port 80; the body, or NULL */
static char *http_get(struct Library *SocketBase, const char *host, const char *path, char *buf, LONG len)
{
    struct hostent *he = gethostbyname((STRPTR)host);
    struct sockaddr_in a;
    struct timeval tv = { 15, 0 };
    LONG s, n = 0, r;
    char *b;
    if (!he)
        return NULL;
    if ((s = socket(AF_INET, SOCK_STREAM, 0)) < 0)
        return NULL;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    memset(&a, 0, sizeof(a));
    a.sin_len = sizeof(a);
    a.sin_family = AF_INET;
    a.sin_port = 80;
    memcpy(&a.sin_addr, he->h_addr, 4);
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) == 0) {
        snprintf(buf, len, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: ZorroMeter/" VERSION
                 " (AmigaOS)\r\nConnection: close\r\n\r\n", path, host);
        if (send(s, buf, strlen(buf), 0) > 0)
            while (n < len - 1 && (r = recv(s, buf + n, len - 1 - n, 0)) > 0)
                n += r;
    }
    CloseSocket(s);
    buf[n] = 0;
    if (n < 12 || strncmp(buf + 8, " 200", 4))
        return NULL;
    b = strstr(buf, "\r\n\r\n");
    return b ? b + 4 : NULL;
}

/* the value after "key": in a JSON text */
static const char *jfind(const char *s, const char *key)
{
    char k[40];
    const char *p;
    snprintf(k, sizeof(k), "\"%s\":", key);
    p = strstr(s, k);
    return p ? p + strlen(k) : NULL;
}

static void jnum(const char *p, char *out, int len)
{
    int n = 0;
    while (p && n < len - 1 && ((*p >= '0' && *p <= '9') || *p == '.' || *p == '-'))
        out[n++] = *p++;
    out[n] = 0;
}

/* a JSON string, UTF-8 made Latin-1 */
static void jstr(const char *p, char *out, int len)
{
    int n = 0;
    if (p && *p == '"')
        for (p++; *p && *p != '"' && n < len - 1; p++) {
            UBYTE c = *p;
            if ((c & 0xe0) == 0xc0 && p[1]) {
                c = ((c & 0x1f) << 6) | (p[1] & 0x3f);
                p++;
            } else if (c >= 0x80)
                continue;
            out[n++] = c;
        }
    out[n] = 0;
}

/* tenths: "14.7" -> 147 */
static WORD tenths(const char *p)
{
    WORD v = 0, neg = 0, d = 0;
    if (!p) return 0;
    if (*p == '-') { neg = 1; p++; }
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    if (*p == '.' && p[1] >= '0' && p[1] <= '9') d = p[1] - '0';
    v = v * 10 + d;
    return neg ? -v : v;
}

/* tenths to whole degrees */
static WORD whole(WORD t)
{
    return (t + (t >= 0 ? 5 : -5)) / 10;
}

/* element n of the JSON array of plain values at p, or NULL */
static const char *jitem(const char *p, int n)
{
    if (!p || *p != '[')
        return NULL;
    for (p++; n > 0; p++) {
        if (!*p || *p == ']')
            return NULL;
        if (*p == ',')
            n--;
    }
    return *p && *p != ']' && *p != 'n' ? p : NULL;    /* n: null */
}

/* the weekday of "2026-12-22": 0 is Sunday */
static UBYTE weekday(int y, int m, int d)
{
    static const UBYTE t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3)
        y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

/* the "daily" part of the answer; its first day is today */
static void read_days(struct Weather *w, const char *b)
{
    const char *tm, *co, *hi, *lo;
    int i;
    w->ndays = 0;
    if (!(b = strstr(b, "\"daily\":{")))
        return;
    for (i = 0; i < NFDAY; i++) {
        struct FDay *d = &w->day[i];
        char t[16];
        int yy, mm, dd;
        tm = jitem(jfind(b, "time"), i + 1);
        co = jitem(jfind(b, "weather_code"), i + 1);
        hi = jitem(jfind(b, "temperature_2m_max"), i + 1);
        lo = jitem(jfind(b, "temperature_2m_min"), i + 1);
        if (!tm || !co || !hi || !lo)
            return;
        jstr(tm, t, sizeof(t));
        if (sscanf(t, "%d-%d-%d", &yy, &mm, &dd) != 3 || mm < 1 || mm > 12)
            return;
        d->wday = weekday(yy, mm, dd);
        jnum(co, t, sizeof(t));
        d->code = atoi(t);
        d->hi = whole(tenths(hi));
        d->lo = whole(tenths(lo));
        w->ndays = i + 1;
    }
}

static void url_encode(char *out, int len, const char *in)
{
    static const char hex[] = "0123456789ABCDEF";
    int n = 0;
    for (; *in && n < len - 7; in++) {
        UBYTE c = *in;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '.' || c == '_' || c == ',')
            out[n++] = c;
        else if (c >= 0x80) {       /* Latin-1 to UTF-8 */
            UBYTE u1 = 0xc0 | (c >> 6), u2 = 0x80 | (c & 0x3f);
            out[n++] = '%'; out[n++] = hex[u1 >> 4]; out[n++] = hex[u1 & 15];
            out[n++] = '%'; out[n++] = hex[u2 >> 4]; out[n++] = hex[u2 & 15];
        } else {
            out[n++] = '%'; out[n++] = hex[c >> 4]; out[n++] = hex[c & 15];
        }
    }
    out[n] = 0;
}

static void weather_entry(void)
{
    struct Library *SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 3);
    static char buf[4096];
    char path[400], q[160];     /* the forecast with all its fields is over 310 */
    struct Weather *w = &wnew;
    w->ok = FALSE;
    w->err[0] = 0;
    if (!SocketBase)
        strcpy(w->err, "No TCP/IP");
    else {
        const char *b;
        if (strcmp(w->forplace, wplace) || !w->lat[0]) {
            char la[16], lo[16];
            w->lat[0] = w->lon[0] = w->name[0] = 0;
            strcpy(w->forplace, wplace);
            /* "37.98,23.72": the place is already where */
            if (sscanf(wplace, "%15[-0-9.] , %15[-0-9.]", la, lo) == 2) {
                strcpy(w->lat, la);
                strcpy(w->lon, lo);
                strncpy(w->name, wplace, sizeof(w->name) - 1);
            } else {
                url_encode(q, sizeof(q), wplace);
                snprintf(path, sizeof(path), "/v1/search?name=%s&count=1&format=json", q);
                if (!(b = http_get(SocketBase, "geocoding-api.open-meteo.com", path, buf, sizeof(buf))))
                    strcpy(w->err, "No connection");
                else if (!jfind(b, "latitude"))
                    strcpy(w->err, "Place not found");
                else {
                    jnum(jfind(b, "latitude"), w->lat, sizeof(w->lat));
                    jnum(jfind(b, "longitude"), w->lon, sizeof(w->lon));
                    jstr(jfind(b, "name"), w->name, sizeof(w->name));
                }
            }
        }
        if (w->lat[0]) {
            snprintf(path, sizeof(path), "/v1/forecast?latitude=%s&longitude=%s&current=temperature_2m,"
                     "weather_code,wind_speed_10m,relative_humidity_2m,is_day"
                     "&hourly=precipitation_probability&forecast_hours=4"
                     "&daily=weather_code,temperature_2m_max,temperature_2m_min&timezone=auto"
                     "&forecast_days=4%s", w->lat, w->lon,
                     wfahr ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : "");
            if (!(b = http_get(SocketBase, "api.open-meteo.com", path, buf, sizeof(buf))))
                strcpy(w->err, "No connection");
            else if (!(b = strstr(b, "\"current\":{")))
                strcpy(w->err, "No weather");
            else {
                char t[16];
                w->temp10 = tenths(jfind(b, "temperature_2m"));
                jnum(jfind(b, "weather_code"), t, sizeof(t));
                w->code = atoi(t);
                jnum(jfind(b, "wind_speed_10m"), t, sizeof(t));
                w->wind = (tenths(t) + 5) / 10;
                jnum(jfind(b, "relative_humidity_2m"), t, sizeof(t));
                w->hum = atoi(t);
                jnum(jfind(b, "is_day"), t, sizeof(t));
                w->night = t[0] == '0';
                read_days(w, b);
                {
                    const char *h = strstr(b, "\"hourly\":{"), *p;
                    int i;
                    for (i = 0; i < 4; i++)
                        w->rain[i] = (p = jitem(jfind(h ? h : "", "precipitation_probability"), i)) ? tenths(p) / 10 : 0;
                }
                w->fahrenheit = wfahr;
                w->ok = TRUE;
            }
        }
        CloseLibrary(SocketBase);
    }
    Forbid();
    wproc = NULL;
    Signal(maintask, 1UL << wsig);
}

/* starts a fetch, unless one runs */
static void weather_fetch(void)
{
    if (wproc || wsig < 0 || !cfg.place[0])
        return;
    wnew = wx;
    strcpy(wplace, cfg.place);
    wfahr = cfg.fahrenheit;
    Forbid();           /* it clears wproc when it ends: not before it is set */
    wproc = CreateNewProcTags(NP_Entry, (ULONG)weather_entry,
                              NP_Name, (ULONG)"ZorroMeter weather",
                              NP_Priority, -1,
                              NP_StackSize, 16384, TAG_DONE);
    Permit();
}

/* the fetch is done: show it */
static void weather_done(void)
{
    if (!wnew.ok && wx.ok && !strcmp(wnew.forplace, wx.forplace) && wnew.fahrenheit == wx.fahrenheit) {
        /* keep what we had; the network was away for a moment */
        strcpy(wx.err, wnew.err);
        return;
    }
    wx = wnew;
}

static void weather_stop(void)
{
    if (wproc)
        Signal((struct Task *)wproc, SIGBREAKF_CTRL_C);   /* breaks recv() */
    while (wproc)
        Delay(5);
}

/* WMO code: a word, and which picture */
enum { WI_SUN, WI_PART, WI_CLOUD, WI_FOG, WI_RAIN, WI_SNOW, WI_STORM };
static const char *wmo_text(WORD c, int *icon)
{
    if (c == 0) { *icon = WI_SUN; return "Clear"; }
    if (c <= 2) { *icon = WI_PART; return c == 1 ? "Mostly clear" : "Partly cloudy"; }
    if (c == 3) { *icon = WI_CLOUD; return "Cloudy"; }
    if (c == 45 || c == 48) { *icon = WI_FOG; return "Fog"; }
    if (c >= 51 && c <= 57) { *icon = WI_RAIN; return "Drizzle"; }
    if (c >= 61 && c <= 67) { *icon = WI_RAIN; return c >= 65 ? "Heavy rain" : "Rain"; }
    if (c >= 71 && c <= 77) { *icon = WI_SNOW; return "Snow"; }
    if (c >= 80 && c <= 82) { *icon = WI_RAIN; return "Showers"; }
    if (c == 85 || c == 86) { *icon = WI_SNOW; return "Snow showers"; }
    if (c >= 95) { *icon = WI_STORM; return "Thunderstorm"; }
    *icon = WI_CLOUD;
    return "";
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

#define PAD 4
#define TICK_US 200000          /* the timer; the meters change once a second */
#define HANDLE_W 4              /* what stays of the bar with Auto-Hide */
#define GRAPH_H 16
#define BAR_H 6

static WORD ox, oy, cw;         /* where the meters go, and their width */
static struct RastPort mrp;     /* to measure, without a window */

/* a half circle in 360 steps, from the left (0) to the right (360), x1024 */
#define GSTEPS 360
static const WORD gcos[GSTEPS + 1] = { -1024, -1024, -1024, -1024, -1023, -1023, -1023, -1022, -1022, -1021, -1020, -1019, -1018, -1017, -1016, -1015, -1014, -1013, -1011, -1010, -1008, -1007, -1005, -1003, -1002, -1000, -998, -996, -994, -991, -989, -987, -984, -982, -979, -977, -974, -971, -968, -965, -962, -959, -956, -953, -949, -946, -943, -939, -935, -932, -928, -924, -920, -916, -912, -908, -904, -900, -896, -891, -887, -882, -878, -873, -868, -864, -859, -854, -849, -844, -839, -834, -828, -823, -818, -812, -807, -801, -796, -790, -784, -779, -773, -767, -761, -755, -749, -743, -737, -730, -724, -718, -711, -705, -698, -692, -685, -679, -672, -665, -658, -651, -644, -637, -630, -623, -616, -609, -602, -595, -587, -580, -573, -565, -558, -550, -543, -535, -527, -520, -512, -504, -496, -489, -481, -473, -465, -457, -449, -441, -433, -425, -416, -408, -400, -392, -384, -375, -367, -359, -350, -342, -333, -325, -316, -308, -299, -291, -282, -274, -265, -256, -248, -239, -230, -222, -213, -204, -195, -187, -178, -169, -160, -151, -143, -134, -125, -116, -107, -98, -89, -80, -71, -63, -54, -45, -36, -27, -18, -9, 0, 9, 18, 27, 36, 45, 54, 63, 71, 80, 89, 98, 107, 116, 125, 134, 143, 151, 160, 169, 178, 187, 195, 204, 213, 222, 230, 239, 248, 256, 265, 274, 282, 291, 299, 308, 316, 325, 333, 342, 350, 359, 367, 375, 384, 392, 400, 408, 416, 425, 433, 441, 449, 457, 465, 473, 481, 489, 496, 504, 512, 520, 527, 535, 543, 550, 558, 565, 573, 580, 587, 595, 602, 609, 616, 623, 630, 637, 644, 651, 658, 665, 672, 679, 685, 692, 698, 705, 711, 718, 724, 730, 737, 743, 749, 755, 761, 767, 773, 779, 784, 790, 796, 801, 807, 812, 818, 823, 828, 834, 839, 844, 849, 854, 859, 864, 868, 873, 878, 882, 887, 891, 896, 900, 904, 908, 912, 916, 920, 924, 928, 932, 935, 939, 943, 946, 949, 953, 956, 959, 962, 965, 968, 971, 974, 977, 979, 982, 984, 987, 989, 991, 994, 996, 998, 1000, 1002, 1003, 1005, 1007, 1008, 1010, 1011, 1013, 1014, 1015, 1016, 1017, 1018, 1019, 1020, 1021, 1022, 1022, 1023, 1023, 1023, 1024, 1024, 1024, 1024 };
static const WORD gsin[GSTEPS + 1] = { 0, 9, 18, 27, 36, 45, 54, 63, 71, 80, 89, 98, 107, 116, 125, 134, 143, 151, 160, 169, 178, 187, 195, 204, 213, 222, 230, 239, 248, 256, 265, 274, 282, 291, 299, 308, 316, 325, 333, 342, 350, 359, 367, 375, 384, 392, 400, 408, 416, 425, 433, 441, 449, 457, 465, 473, 481, 489, 496, 504, 512, 520, 527, 535, 543, 550, 558, 565, 573, 580, 587, 595, 602, 609, 616, 623, 630, 637, 644, 651, 658, 665, 672, 679, 685, 692, 698, 705, 711, 718, 724, 730, 737, 743, 749, 755, 761, 767, 773, 779, 784, 790, 796, 801, 807, 812, 818, 823, 828, 834, 839, 844, 849, 854, 859, 864, 868, 873, 878, 882, 887, 891, 896, 900, 904, 908, 912, 916, 920, 924, 928, 932, 935, 939, 943, 946, 949, 953, 956, 959, 962, 965, 968, 971, 974, 977, 979, 982, 984, 987, 989, 991, 994, 996, 998, 1000, 1002, 1003, 1005, 1007, 1008, 1010, 1011, 1013, 1014, 1015, 1016, 1017, 1018, 1019, 1020, 1021, 1022, 1022, 1023, 1023, 1023, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1023, 1023, 1023, 1022, 1022, 1021, 1020, 1019, 1018, 1017, 1016, 1015, 1014, 1013, 1011, 1010, 1008, 1007, 1005, 1003, 1002, 1000, 998, 996, 994, 991, 989, 987, 984, 982, 979, 977, 974, 971, 968, 965, 962, 959, 956, 953, 949, 946, 943, 939, 935, 932, 928, 924, 920, 916, 912, 908, 904, 900, 896, 891, 887, 882, 878, 873, 868, 864, 859, 854, 849, 844, 839, 834, 828, 823, 818, 812, 807, 801, 796, 790, 784, 779, 773, 767, 761, 755, 749, 743, 737, 730, 724, 718, 711, 705, 698, 692, 685, 679, 672, 665, 658, 651, 644, 637, 630, 623, 616, 609, 602, 595, 587, 580, 573, 565, 558, 550, 543, 535, 527, 520, 512, 504, 496, 489, 481, 473, 465, 457, 449, 441, 433, 425, 416, 408, 400, 392, 384, 375, 367, 359, 350, 342, 333, 325, 316, 308, 299, 291, 282, 274, 265, 256, 248, 239, 230, 222, 213, 204, 195, 187, 178, 169, 160, 151, 143, 134, 125, 116, 107, 98, 89, 80, 71, 63, 54, 45, 36, 27, 18, 9, 0 };

/* the themes: the colours of a widget; ~0 is the Workbench's own pen */
enum { TP_BG, TP_TEXT, TP_HI, TP_EDGE, TP_EDGE2, TP_TRACK, TP_OK, TP_WARN, TP_CRIT, TP_OK2, TP_WARN2, TP_CRIT2, TP_BLUE, TP_CLOUD, TP_DARK, TP_FACE, TP_TICK, TP_HAND, TP_SEC, TP_GHOST, NTP };
#define NTHEME 6
static const char *themename[NTHEME + 1] = { "Workbench", "Midnight", "Light", "Neon", "Phosphor", "Sunset", NULL };
static const ULONG thrgb[NTHEME][NTP] = {
    { 0xffffffffUL, 0xffffffffUL, 0xffffffffUL, 0xffffffffUL, 0xffffffffUL, 0x707078, 0x3cb04a, 0xf0a020, 0xe03030, 0x3a7044, 0x8a6c3a, 0x844044, 0x3078e0, 0xe8e8f0, 0x808490, 0xe8e8f0, 0xffffffffUL, 0xffffffffUL, 0xe03030, 0x9a9aa2 },
    { 0x161c2c, 0xc8d2e6, 0xffffff, 0x323c58, 0x06080e, 0x2a3248, 0x4fd1c5, 0xf6c453, 0xff5d6c, 0x2e686c, 0x74633c, 0x783747, 0x5aa9ff, 0xd8deea, 0x7c88a0, 0x202a40, 0x8a96b0, 0xe6ecf8, 0xff5d6c, 0x222a3e },
    { 0xeeeef2, 0x303036, 0x000000, 0xffffff, 0xa8a8b4, 0xd0d0d8, 0x2e9e4a, 0xe08a00, 0xd83030, 0x9dccab, 0xe8c48c, 0xe59ea1, 0x2a6ad8, 0x8c96a8, 0x6a7080, 0xffffff, 0x6a6a74, 0x202024, 0xd83030, 0xdcdce2 },
    { 0x0e0618, 0xd8c8f8, 0xffffff, 0x4a2470, 0x000000, 0x2a1844, 0x00f0c8, 0xffd000, 0xff2a8a, 0x086862, 0x735b0e, 0x731548, 0x3ad0ff, 0xe0d8ff, 0x8070b0, 0x180c2a, 0xa088c8, 0x00f0c8, 0xff2a8a, 0x20102e },
    { 0x031003, 0x3ce05a, 0x8cff9c, 0x145a1e, 0x000000, 0x0c2a10, 0x5cff7a, 0xd8ff40, 0xff7040, 0x287435, 0x5c741d, 0x6d381d, 0x40e0a0, 0x8cffa0, 0x2a8a3a, 0x062006, 0x2aa040, 0x8cff9c, 0xd8ff40, 0x0a200c },
    { 0x2a1424, 0xf0d0c4, 0xfff4ea, 0x5a3048, 0x10040c, 0x4a2a3a, 0xffb347, 0xff7b54, 0xff3d6e, 0x835733, 0x833f38, 0x832543, 0xc878ff, 0xffd6c0, 0xb08090, 0x3a1c30, 0xd09a90, 0xffe8d6, 0xff3d6e, 0x3a1e32 }
};
static const UBYTE thdri[NTP] = { BACKGROUNDPEN, TEXTPEN, HIGHLIGHTTEXTPEN, SHINEPEN, SHADOWPEN, SHADOWPEN, FILLPEN, FILLPEN, SHADOWPEN, FILLPEN, FILLPEN, SHADOWPEN, FILLPEN, SHINEPEN, SHADOWPEN, SHINEPEN, SHADOWPEN, TEXTPEN, SHADOWPEN, BACKGROUNDPEN };
static LONG tpen[NTHEME][NTP];
static BOOL tgot[NTHEME];
static UWORD tc[NTP];           /* the pens of the widget being drawn */

static void use_theme(int t)
{
    struct ColorMap *cm = scr->ViewPort.ColorMap;
    int i;
    if (t < 0 || t >= NTHEME)
        t = 0;
    if (!tgot[t]) {
#define C32(c) ((ULONG)(c) * 0x01010101UL)
        for (i = 0; i < NTP; i++) {
            ULONG c = thrgb[t][i];
            tpen[t][i] = c == 0xffffffffUL ? -1 :
                ObtainBestPen(cm, C32(c >> 16 & 255), C32(c >> 8 & 255), C32(c & 255),
                              OBP_Precision, PRECISION_EXACT, TAG_DONE);
        }
        tgot[t] = TRUE;
    }
    for (i = 0; i < NTP; i++)
        tc[i] = tpen[t][i] >= 0 ? (UWORD)tpen[t][i] : dri->dri_Pens[thdri[i]];
}

static void get_pens(void)
{
    use_theme(0);
}

static void free_pens(void)
{
    struct ColorMap *cm = scr->ViewPort.ColorMap;
    int t, i;
    for (t = 0; t < NTHEME; t++)
        if (tgot[t]) {
            for (i = 0; i < NTP; i++)
                if (tpen[t][i] >= 0)
                    ReleasePen(cm, tpen[t][i]);
            tgot[t] = FALSE;
        }
}

/* green, amber, red by how full something is */
static UWORD level_pen(ULONG pct)
{
    return pct < 70 ? tc[TP_OK] : pct < 90 ? tc[TP_WARN] : tc[TP_CRIT];
}

/* short sizes for a slim bar: 980K 9.9M 257M 1.9G 120G */
/* red already at the limit of the alert, when that is on */
static UWORD limit_pen(ULONG pct, int a)
{
    return al[a].on && pct >= al[a].limit ? tc[TP_CRIT] : level_pen(pct);
}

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
    SetAPen(rp, tc[TP_EDGE2]);
    Move(rp, x, y + h - 1); Draw(rp, x, y); Draw(rp, x + w - 1, y);
    SetAPen(rp, tc[TP_EDGE]);
    Draw(rp, x + w - 1, y + h - 1); Draw(rp, x + 1, y + h - 1);
}

static void bar(struct RastPort *rp, WORD y, ULONG part, ULONG whole, UWORD p)
{
    WORD f, w = cw;
    bevel(rp, ox, y, w, BAR_H);
    SetAPen(rp, tc[TP_TRACK]);
    RectFill(rp, ox + 1, y + 1, ox + w - 2, y + BAR_H - 2);
    f = whole ? (WORD)((double)part * (w - 2) / whole) : 0;
    if (f > w - 2) f = w - 2;
    if (f > 0) {
        SetAPen(rp, p);
        RectFill(rp, ox + 1, y + 1, ox + f, y + BAR_H - 2);
    }
}

static WORD gauge_r(void)
{
    WORD r = (cw - 2) / 2;
    return r > 60 ? 60 : r;
}

/* a half circle dial with a needle */
static void gauge(struct RastPort *rp, WORD y, ULONG part, ULONG whole, UWORD p)
{
    WORD r = gauge_r(), t = r / 4 < 4 ? 4 : r / 4, cx = ox + cw / 2, cy = y + r, i, at;
    UWORD tp = tc[TP_TRACK];
    at = whole ? (WORD)((double)(part > whole ? whole : part) * GSTEPS / whole) : 0;
    for (i = 0; i <= GSTEPS; i++) {
        SetAPen(rp, i <= at && part ? p : tp);
        Move(rp, cx + gcos[i] * (r - t) / 1024, cy - gsin[i] * (r - t) / 1024);
        Draw(rp, cx + gcos[i] * r / 1024, cy - gsin[i] * r / 1024);
    }
    /* ticks at a quarter, a half, three quarters */
    SetAPen(rp, tc[TP_BG]);
    for (i = GSTEPS / 4; i < GSTEPS; i += GSTEPS / 4) {
        Move(rp, cx + gcos[i] * (r - t) / 1024, cy - gsin[i] * (r - t) / 1024);
        Draw(rp, cx + gcos[i] * r / 1024, cy - gsin[i] * r / 1024);
    }
    SetAPen(rp, tc[TP_TEXT]);
    Move(rp, cx, cy);
    Draw(rp, cx + gcos[at] * (r - 2) / 1024, cy - gsin[at] * (r - 2) / 1024);
    RectFill(rp, cx - 1, cy - 1, cx + 1, cy);
}

/* a whole circle in 720 steps from twelve o'clock, x1024: sin; cos is
 * a quarter further on */
static const WORD rsin[720] = { 0, 9, 18, 27, 36, 45, 54, 63, 71, 80, 89, 98, 107, 116, 125, 134, 143, 151, 160, 169, 178, 187, 195, 204, 213, 222, 230, 239, 248, 256, 265, 274, 282, 291, 299, 308, 316, 325, 333, 342, 350, 359, 367, 375, 384, 392, 400, 408, 416, 425, 433, 441, 449, 457, 465, 473, 481, 489, 496, 504, 512, 520, 527, 535, 543, 550, 558, 565, 573, 580, 587, 595, 602, 609, 616, 623, 630, 637, 644, 651, 658, 665, 672, 679, 685, 692, 698, 705, 711, 718, 724, 730, 737, 743, 749, 755, 761, 767, 773, 779, 784, 790, 796, 801, 807, 812, 818, 823, 828, 834, 839, 844, 849, 854, 859, 864, 868, 873, 878, 882, 887, 891, 896, 900, 904, 908, 912, 916, 920, 924, 928, 932, 935, 939, 943, 946, 949, 953, 956, 959, 962, 965, 968, 971, 974, 977, 979, 982, 984, 987, 989, 991, 994, 996, 998, 1000, 1002, 1003, 1005, 1007, 1008, 1010, 1011, 1013, 1014, 1015, 1016, 1017, 1018, 1019, 1020, 1021, 1022, 1022, 1023, 1023, 1023, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1023, 1023, 1023, 1022, 1022, 1021, 1020, 1019, 1018, 1017, 1016, 1015, 1014, 1013, 1011, 1010, 1008, 1007, 1005, 1003, 1002, 1000, 998, 996, 994, 991, 989, 987, 984, 982, 979, 977, 974, 971, 968, 965, 962, 959, 956, 953, 949, 946, 943, 939, 935, 932, 928, 924, 920, 916, 912, 908, 904, 900, 896, 891, 887, 882, 878, 873, 868, 864, 859, 854, 849, 844, 839, 834, 828, 823, 818, 812, 807, 801, 796, 790, 784, 779, 773, 767, 761, 755, 749, 743, 737, 730, 724, 718, 711, 705, 698, 692, 685, 679, 672, 665, 658, 651, 644, 637, 630, 623, 616, 609, 602, 595, 587, 580, 573, 565, 558, 550, 543, 535, 527, 520, 512, 504, 496, 489, 481, 473, 465, 457, 449, 441, 433, 425, 416, 408, 400, 392, 384, 375, 367, 359, 350, 342, 333, 325, 316, 308, 299, 291, 282, 274, 265, 256, 248, 239, 230, 222, 213, 204, 195, 187, 178, 169, 160, 151, 143, 134, 125, 116, 107, 98, 89, 80, 71, 63, 54, 45, 36, 27, 18, 9, 0, -9, -18, -27, -36, -45, -54, -63, -71, -80, -89, -98, -107, -116, -125, -134, -143, -151, -160, -169, -178, -187, -195, -204, -213, -222, -230, -239, -248, -256, -265, -274, -282, -291, -299, -308, -316, -325, -333, -342, -350, -359, -367, -375, -384, -392, -400, -408, -416, -425, -433, -441, -449, -457, -465, -473, -481, -489, -496, -504, -512, -520, -527, -535, -543, -550, -558, -565, -573, -580, -587, -595, -602, -609, -616, -623, -630, -637, -644, -651, -658, -665, -672, -679, -685, -692, -698, -705, -711, -718, -724, -730, -737, -743, -749, -755, -761, -767, -773, -779, -784, -790, -796, -801, -807, -812, -818, -823, -828, -834, -839, -844, -849, -854, -859, -864, -868, -873, -878, -882, -887, -891, -896, -900, -904, -908, -912, -916, -920, -924, -928, -932, -935, -939, -943, -946, -949, -953, -956, -959, -962, -965, -968, -971, -974, -977, -979, -982, -984, -987, -989, -991, -994, -996, -998, -1000, -1002, -1003, -1005, -1007, -1008, -1010, -1011, -1013, -1014, -1015, -1016, -1017, -1018, -1019, -1020, -1021, -1022, -1022, -1023, -1023, -1023, -1024, -1024, -1024, -1024, -1024, -1024, -1024, -1023, -1023, -1023, -1022, -1022, -1021, -1020, -1019, -1018, -1017, -1016, -1015, -1014, -1013, -1011, -1010, -1008, -1007, -1005, -1003, -1002, -1000, -998, -996, -994, -991, -989, -987, -984, -982, -979, -977, -974, -971, -968, -965, -962, -959, -956, -953, -949, -946, -943, -939, -935, -932, -928, -924, -920, -916, -912, -908, -904, -900, -896, -891, -887, -882, -878, -873, -868, -864, -859, -854, -849, -844, -839, -834, -828, -823, -818, -812, -807, -801, -796, -790, -784, -779, -773, -767, -761, -755, -749, -743, -737, -730, -724, -718, -711, -705, -698, -692, -685, -679, -672, -665, -658, -651, -644, -637, -630, -623, -616, -609, -602, -595, -587, -580, -573, -565, -558, -550, -543, -535, -527, -520, -512, -504, -496, -489, -481, -473, -465, -457, -449, -441, -433, -425, -416, -408, -400, -392, -384, -375, -367, -359, -350, -342, -333, -325, -316, -308, -299, -291, -282, -274, -265, -256, -248, -239, -230, -222, -213, -204, -195, -187, -178, -169, -160, -151, -143, -134, -125, -116, -107, -98, -89, -80, -71, -63, -54, -45, -36, -27, -18, -9 };

static int istyle;              /* the style of the meter being drawn */
static int tcol, tcols;         /* rings and gauges side by side */
static WORD trow_y, trow_h;

/* ends a row of tiles: how much lower the next thing goes */
static WORD tile_flush(void)
{
    WORD h = tcol ? trow_h : 0;
    tcol = 0;
    trow_h = 0;
    return h;
}

static WORD ring_r(void)
{
    WORD r = (cw - 2) / 2;
    return r > 60 ? 60 : r;
}

/* a ring, filled clockwise from twelve by part/whole */
static void ring(struct RastPort *rp, WORD y, ULONG part, ULONG whole, UWORD p)
{
    WORD r = ring_r(), t = r / 5 < 3 ? 3 : r / 5, cx = ox + cw / 2, cy = y + r, a, at, step = r >= 40 ? 1 : 2;
    UWORD tp = tc[TP_TRACK], cur = 0xffff;
    at = whole ? (WORD)((double)(part > whole ? whole : part) * 720 / whole) : 0;
    if (part && !at)
        at = 1;
    for (a = 0; a < 720; a += step) {
        UWORD want = a < at ? p : tp;
        WORD s = rsin[a], c = rsin[(a + 180) % 720];
        if (want != cur)
            SetAPen(rp, cur = want);
        Move(rp, cx + s * (r - t) / 1024, cy - c * (r - t) / 1024);
        Draw(rp, cx + s * r / 1024, cy - c * r / 1024);
    }
}

static WORD graph_h(void)
{
    WORD h = cw / 5;
    return h < GRAPH_H ? GRAPH_H : h > 40 ? 40 : h;
}

/* the darker colour under a graph line */
static UWORD dim_pen(UWORD p)
{
    if (p == tc[TP_OK]) return tc[TP_OK2];
    if (p == tc[TP_WARN]) return tc[TP_WARN2];
    if (p == tc[TP_CRIT]) return tc[TP_CRIT2];
    return p;
}

/* the last seconds as a line with the area under it filled */
static void graph(struct RastPort *rp, WORD y, struct Hist *h, ULONG whole, UWORD p)
{
    WORD gx, n, i0, w = cw, gh = graph_h(), prev = -1;
    bevel(rp, ox, y, w, gh);
    SetAPen(rp, tc[TP_TRACK]);
    RectFill(rp, ox + 1, y + 1, ox + w - 2, y + gh - 2);
    n = w - 2 < (WORD)h->n ? w - 2 : (WORD)h->n;
    i0 = h->n - n;
    for (gx = 0; gx < n; gx++) {
        ULONG v = h->v[i0 + gx];
        WORD t = whole ? (WORD)((double)(v > whole ? whole : v) * (gh - 3) / whole) : 0;
        WORD x = ox + w - 1 - n + gx, top = y + gh - 2 - t;
        UWORD bright = whole == 100 ? level_pen(v) : p;
        if (t > 0) {
            SetAPen(rp, dim_pen(bright));
            RectFill(rp, x, top + 1, x, y + gh - 2);
        }
        SetAPen(rp, bright);
        if (prev >= 0) {
            Move(rp, x - 1, prev);
            Draw(rp, x, top);
        } else
            RectFill(rp, x, top, x, top);
        prev = top;
    }
}

/* one meter in the space ox, cw: a label and a value, and the bar,
 * gauge, graph or ring; h = NULL: no history (disks), a bar for a graph */
static WORD meter_one(struct RastPort *rp, BOOL paint, WORD y, const char *label, const char *val,
                      ULONG part, ULONG whole, struct Hist *h, ULONG hwhole, UWORD p)
{
    char l[32];
    WORD vw = TextLength(rp, (STRPTR)val, strlen(val));
    strncpy(l, label, sizeof(l) - 1);
    l[sizeof(l) - 1] = 0;
    if (istyle == STYLE_RINGS) {
        WORD r = ring_r();
        if (paint) {
            ring(rp, y, part, whole, p);
            text_centre(rp, y + r - fh / 2, val, tc[TP_HI]);
            trunc_to(rp, l, cw);
            text_centre(rp, y + 2 * r + 2, l, tc[TP_TEXT]);
        }
        return 2 * r + 2 + fh + 4;
    }
    if (istyle == STYLE_GAUGES) {
        WORD r = gauge_r();
        char t[48];
        if (paint) {
            gauge(rp, y, part, whole, p);
            trunc_to(rp, l, cw - vw - TextLength(rp, (STRPTR)" ", 1));
            snprintf(t, sizeof(t), "%s %s", l, val);
            text_centre(rp, y + r + 2, t, tc[TP_TEXT]);
        }
        return r + 2 + fh + 3;
    }
    if (paint) {
        trunc_to(rp, l, cw - vw - 3);
        text(rp, ox, y, l, tc[TP_TEXT]);
        text_right(rp, ox + cw, y, val, tc[TP_TEXT]);
    }
    if (istyle == STYLE_GRAPHS && h) {
        if (paint)
            graph(rp, y + fh + 1, h, hwhole, p);
        return fh + 1 + graph_h() + 3;
    }
    if (paint)
        bar(rp, y + fh + 1, part, whole, p);
    return fh + 1 + BAR_H + 3;
}

/* a meter; rings and gauges go side by side when the bar is wide */
static WORD meter(struct RastPort *rp, BOOL paint, WORD y, const char *label, const char *val,
                  ULONG part, ULONG whole, struct Hist *h, ULONG hwhole, UWORD p)
{
    if ((istyle == STYLE_GAUGES || istyle == STYLE_RINGS) && tcols > 1) {
        WORD sox = ox, scw = cw, tw = (cw - (tcols - 1) * 4) / tcols, mh;
        if (tcol == 0) {
            trow_y = y;
            trow_h = 0;
        }
        ox = sox + tcol * (tw + 4);
        cw = tw;
        mh = meter_one(rp, paint, trow_y, label, val, part, whole, h, hwhole, p);
        ox = sox;
        cw = scw;
        if (mh > trow_h)
            trow_h = mh;
        if (++tcol == tcols)
            return tile_flush();
        return 0;
    }
    {
        WORD fl = tile_flush();
        return fl + meter_one(rp, paint, y + fl, label, val, part, whole, h, hwhole, p);
    }
}

/* a line of text: s at the left, r at the right */
static WORD line(struct RastPort *rp, BOOL paint, WORD y, const char *s, const char *r, UWORD p)
{
    WORD fl = tile_flush();
    y += fl;
    if (paint) {
        char l[48];
        WORD rw = r ? TextLength(rp, (STRPTR)r, strlen(r)) + 3 : 0;
        strncpy(l, s, sizeof(l) - 1);
        l[sizeof(l) - 1] = 0;
        trunc_to(rp, l, cw - rw);
        text(rp, ox, y, l, p);
        if (r)
            text_right(rp, ox + cw, y, r, tc[TP_TEXT]);
    }
    return fl + fh + 1;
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
        SetAPen(rp, k < bars ? tc[TP_OK] : tc[TP_TRACK]);
        RectFill(rp, bx + k * 4, y + fh - 1 - bh, bx + k * 4 + 2, y + fh - 1);
    }
}

/* sixty steps around a clock face, from twelve, x1024 */
static const WORD csin[60] = { 0, 107, 213, 316, 416, 512, 602, 685, 761, 828, 887, 935, 974, 1002, 1018, 1024, 1018, 1002, 974, 935, 887, 828, 761, 685, 602, 512, 416, 316, 213, 107, 0, -107, -213, -316, -416, -512, -602, -685, -761, -828, -887, -935, -974, -1002, -1018, -1024, -1018, -1002, -974, -935, -887, -828, -761, -685, -602, -512, -416, -316, -213, -107 };
static const WORD ccos[60] = { 1024, 1018, 1002, 974, 935, 887, 828, 761, 685, 602, 512, 416, 316, 213, 107, 0, -107, -213, -316, -416, -512, -602, -685, -761, -828, -887, -935, -974, -1002, -1018, -1024, -1018, -1002, -974, -935, -887, -828, -761, -685, -602, -512, -416, -316, -213, -107, 0, 107, 213, 316, 416, 512, 602, 685, 761, 828, 887, 935, 974, 1002, 1018 };

static void fcircle(struct RastPort *rp, WORD cx, WORD cy, WORD r)
{
    WORD y;
    for (y = -r; y <= r; y++) {
        WORD dx = 0;
        while ((dx + 1) * (dx + 1) + y * y <= r * r)
            dx++;
        Move(rp, cx - dx, cy + y);
        Draw(rp, cx + dx, cy + y);
    }
}

static void hand(struct RastPort *rp, WORD cx, WORD cy, int pos, WORD len, int thick)
{
    WORD x2 = cx + csin[pos] * len / 1024, y2 = cy - ccos[pos] * len / 1024;
    Move(rp, cx, cy); Draw(rp, x2, y2);
    if (thick) {
        Move(rp, cx + 1, cy); Draw(rp, x2 + 1, y2);
        Move(rp, cx, cy + 1); Draw(rp, x2, y2 + 1);
    }
}

static WORD clock_r(void)
{
    WORD r = cw / 2 - 2;
    return r > 60 ? 60 : r;
}

/* seven segment digits: a b c d e f g */
static const UBYTE segs[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };

static void digit(struct RastPort *rp, WORD x, WORD y, WORD dw, WORD dh, WORD t, int n)
{
    WORD ym = y + dh / 2, k;
    UBYTE m = n >= 0 ? segs[n] : 0;
    for (k = 0; k < 7; k++) {
        WORD x0, y0, x1, y1;
        switch (k) {
        case 0: x0 = x + t; x1 = x + dw - 1 - t; y0 = y; y1 = y + t - 1; break;
        case 1: x0 = x + dw - t; x1 = x + dw - 1; y0 = y + t; y1 = ym - (t + 1) / 2 - 1; break;
        case 2: x0 = x + dw - t; x1 = x + dw - 1; y0 = ym + t / 2 + 1; y1 = y + dh - 1 - t; break;
        case 3: x0 = x + t; x1 = x + dw - 1 - t; y0 = y + dh - t; y1 = y + dh - 1; break;
        case 4: x0 = x; x1 = x + t - 1; y0 = ym + t / 2 + 1; y1 = y + dh - 1 - t; break;
        case 5: x0 = x; x1 = x + t - 1; y0 = y + t; y1 = ym - (t + 1) / 2 - 1; break;
        default: x0 = x + t; x1 = x + dw - 1 - t; y0 = ym - t / 2; y1 = ym - t / 2 + t - 1; break;
        }
        if (k == 0 || k == 3 || k == 6) {
            x0++;
            x1--;
        }
        SetAPen(rp, m & (1 << k) ? tc[TP_HI] : tc[TP_GHOST]);
        if (x1 >= x0 && y1 >= y0)
            RectFill(rp, x0, y0, x1, y1);
    }
}

/* the size of the big clock's digits */
static void big_size(WORD *dw, WORD *dh, WORD *t)
{
    *dw = cw * 5 / 26;
    if (*dw > 30)
        *dw = 30;
    *dh = *dw * 7 / 4;
    *t = *dw / 6 < 2 ? 2 : *dw / 6;
}

static WORD draw_clock(struct RastPort *rp, BOOL paint, WORD y)
{
    struct DateTime dt;
    char day[12], date[16], tm[12], a[32];
    DateStamp(&dt.dat_Stamp);
    dt.dat_Format = FORMAT_DOS;
    dt.dat_Flags = 0;
    dt.dat_StrDay = (STRPTR)day;
    dt.dat_StrDate = (STRPTR)date;
    dt.dat_StrTime = (STRPTR)tm;
    DateToStr(&dt);
    day[3] = 0;
    date[6] = 0;                    /* 22-Dec */
    snprintf(a, sizeof(a), "%s %s", day, date);
    if (W->style[IT_CLOCK] == 2) {
        WORD dw, dh, t, g, x;
        big_size(&dw, &dh, &t);
        g = dw / 5 < 2 ? 2 : dw / 5;
        if (paint) {
            LONG m = dt.dat_Stamp.ds_Minute, sec = dt.dat_Stamp.ds_Tick / TICKS_PER_SECOND;
            WORD hh = (WORD)(m / 60 % 24), mm = (WORD)(m % 60), cwd = t + 2 * g;
            x = ox + (cw - (4 * dw + 2 * g + cwd)) / 2;
            digit(rp, x, y + 2, dw, dh, t, hh >= 10 ? hh / 10 : -1);
            digit(rp, x + dw + g, y + 2, dw, dh, t, hh % 10);
            x += 2 * dw + g;
            SetAPen(rp, sec & 1 ? tc[TP_GHOST] : tc[TP_HI]);
            RectFill(rp, x + g, y + 2 + dh / 3 - t / 2, x + g + t - 1, y + 2 + dh / 3 - t / 2 + t - 1);
            RectFill(rp, x + g, y + 2 + dh * 2 / 3 - t / 2, x + g + t - 1, y + 2 + dh * 2 / 3 - t / 2 + t - 1);
            x += cwd;
            digit(rp, x, y + 2, dw, dh, t, mm / 10);
            digit(rp, x + dw + g, y + 2, dw, dh, t, mm % 10);
            text_centre(rp, y + 2 + dh + 4, a, tc[TP_TEXT]);
        }
        return 2 + dh + 4 + fh + 5;
    }
    if (W->style[IT_CLOCK] == 1) {
        WORD r = clock_r(), cx = ox + cw / 2, cy = y + r + 1, k;
        if (paint) {
            LONG m = dt.dat_Stamp.ds_Minute, sec = dt.dat_Stamp.ds_Tick / TICKS_PER_SECOND;
            SetAPen(rp, tc[TP_FACE]);
            fcircle(rp, cx, cy, r);
            SetAPen(rp, tc[TP_TICK]);
            DrawEllipse(rp, cx, cy, r, r);
            for (k = 0; k < 60; k += 5) {
                WORD in = k % 15 ? r - r / 8 - 1 : r - r / 5 - 1;
                Move(rp, cx + csin[k] * in / 1024, cy - ccos[k] * in / 1024);
                Draw(rp, cx + csin[k] * (r - 1) / 1024, cy - ccos[k] * (r - 1) / 1024);
            }
            SetAPen(rp, tc[TP_HAND]);
            hand(rp, cx, cy, (int)((m / 60 % 12) * 5 + (m % 60) / 12), r * 5 / 10, 1);
            hand(rp, cx, cy, (int)(m % 60), r * 8 / 10, 1);
            SetAPen(rp, tc[TP_SEC]);
            hand(rp, cx, cy, (int)(sec % 60), r * 9 / 10, 0);
            RectFill(rp, cx - 1, cy - 1, cx + 1, cy + 1);
            text_centre(rp, cy + r + 3, a, tc[TP_TEXT]);
        }
        return 2 * r + 3 + fh + 5;
    }
    if (paint) {
        text_centre(rp, y, tm, tc[TP_HI]);
        text_centre(rp, y + fh + 1, a, tc[TP_TEXT]);
    }
    return 2 * (fh + 1) + 4;
}

static void cloud(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h, UWORD p)
{
    WORD r = h / 3 < 2 ? 2 : h / 3;
    SetAPen(rp, p);
    fcircle(rp, x + r + 1, y + h - r - 1, r);
    fcircle(rp, x + w / 2, y + h - r * 2 + 1, r + 1 > h / 2 ? h / 2 : r + 1);
    fcircle(rp, x + w - r - 2, y + h - r - 1, r);
    RectFill(rp, x + r + 1, y + h - r - 1, x + w - r - 2, y + h - 1);
}

/* a little picture of the weather in w x h */
static void wicon(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h, int ic, BOOL night)
{
    WORD k;
    UWORD sun = tc[TP_WARN], cl = tc[TP_CLOUD], dk = tc[TP_DARK];
    if (ic == WI_SUN || ic == WI_PART) {
        WORD r = ic == WI_SUN ? h / 3 - 1 : h / 4;
        WORD cx = ic == WI_SUN ? x + w / 2 : x + w / 2 + r / 2;
        WORD cy = ic == WI_SUN ? y + h / 2 : y + r + 3;
        if (night) {
            /* a crescent moon */
            r = r + 2;
            SetAPen(rp, tc[TP_CLOUD]);
            fcircle(rp, cx, cy, r);
            SetAPen(rp, tc[TP_BG]);
            fcircle(rp, cx + r / 2 + 1, cy - r / 3, r - 1);
            if (ic == WI_PART)
                cloud(rp, x, y + h / 3, w * 3 / 4, h * 2 / 3, cl);
            return;
        }
        SetAPen(rp, sun);
        fcircle(rp, cx, cy, r);
        for (k = 0; k < 60; k += 8) {
            Move(rp, cx + csin[k] * (r + 2) / 1024, cy - ccos[k] * (r + 2) / 1024);
            Draw(rp, cx + csin[k] * (r + 4) / 1024, cy - ccos[k] * (r + 4) / 1024);
        }
        if (ic == WI_PART)
            cloud(rp, x, y + h / 3, w * 3 / 4, h * 2 / 3, cl);
        return;
    }
    if (ic == WI_FOG) {
        SetAPen(rp, dk);
        for (k = 0; k < 4; k++)
            RectFill(rp, x + (k & 1) * 3, y + 3 + k * (h - 4) / 4,
                     x + w - 1 - (k & 1 ? 0 : 3), y + 4 + k * (h - 4) / 4);
        return;
    }
    cloud(rp, x, y, w, h * 2 / 3, ic == WI_CLOUD ? cl : dk);
    if (ic == WI_RAIN) {
        SetAPen(rp, tc[TP_BLUE]);
        for (k = x + 3; k < x + w - 2; k += 4) {
            Move(rp, k + 1, y + h * 2 / 3 + 1);
            Draw(rp, k - 1, y + h - 1);
        }
    } else if (ic == WI_SNOW) {
        SetAPen(rp, cl);
        for (k = x + 3; k < x + w - 2; k += 5) {
            WORD sy = y + h * 2 / 3 + 3 + ((k / 5) & 1) * 3;
            Move(rp, k - 1, sy); Draw(rp, k + 1, sy);
            Move(rp, k, sy - 1); Draw(rp, k, sy + 1);
        }
    } else if (ic == WI_STORM) {
        WORD bx = x + w / 2, by = y + h * 2 / 3;
        SetAPen(rp, sun);
        Move(rp, bx + 1, by); Draw(rp, bx - 2, by + h / 6); Draw(rp, bx + 2, by + h / 6);
        Draw(rp, bx - 1, y + h - 1);
    }
}

/* the next days: side by side where they fit, else a line for each */
static WORD draw_days(struct RastPort *rp, BOOL paint, WORD y)
{
    static const char *dn[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    WORD ih = fh + 4 < 14 ? 14 : fh + 4, iw = ih * 5 / 4;
    WORD colw = cw / NFDAY, y0 = y;
    BOOL cols = colw >= TextLength(rp, (STRPTR)"-10\xb0", 4) + 4 && colw >= iw + 4;
    char h[12], l[12];
    int i, ic;

    if (paint) {                /* a thin line above */
        SetAPen(rp, tc[TP_TRACK]);
        Move(rp, ox, y + 1);
        Draw(rp, ox + cw - 1, y + 1);
    }
    y += 5;
    for (i = 0; i < wx.ndays; i++) {
        struct FDay *d = &wx.day[i];
        const char *n = dn[d->wday];
        wmo_text(d->code, &ic);
        if (cols) {
            WORD mx = ox + i * colw + colw / 2;
            if (paint) {
                snprintf(h, sizeof(h), "%ld\xb0", (long)d->hi);
                snprintf(l, sizeof(l), "%ld\xb0", (long)d->lo);
                text(rp, mx - TextLength(rp, (STRPTR)n, 3) / 2, y, n, tc[TP_TEXT]);
                wicon(rp, mx - iw / 2, y + fh + 2, iw, ih, ic, FALSE);
                text(rp, mx - TextLength(rp, (STRPTR)h, strlen(h)) / 2, y + fh + ih + 5, h, tc[TP_HI]);
                text(rp, mx - TextLength(rp, (STRPTR)l, strlen(l)) / 2, y + 2 * fh + ih + 6, l, tc[TP_TEXT]);
            }
        } else {
            if (paint) {
                WORD ty = y + (ih - fh) / 2, x = ox + TextLength(rp, (STRPTR)"Wed", 3) + 4, lw, hw;
                snprintf(h, sizeof(h), "%ld", (long)d->hi);
                snprintf(l, sizeof(l), "/%ld", (long)d->lo);
                lw = TextLength(rp, (STRPTR)l, strlen(l));
                hw = TextLength(rp, (STRPTR)h, strlen(h));
                if (x + hw + lw > ox + cw) {    /* no room for both: the highest */
                    strcpy(l, "\xb0");
                    lw = TextLength(rp, (STRPTR)l, 1);
                }
                text(rp, ox, ty, n, tc[TP_TEXT]);
                if (x + iw + 2 <= ox + cw - lw - hw)
                    wicon(rp, x, y, iw, ih, ic, FALSE);
                text(rp, ox + cw - lw - hw, ty, h, tc[TP_HI]);
                text(rp, ox + cw - lw, ty, l, tc[TP_TEXT]);
            }
            y += ih + 2;
        }
    }
    if (cols)
        y += 3 * fh + ih + 7;
    return y - y0;
}

static WORD draw_weather(struct RastPort *rp, BOOL paint, WORD y)
{
    WORD y0 = y;
    char a[32], b[24];
    if (!cfg.place[0]) {
        y += line(rp, paint, y, "Weather:", NULL, tc[TP_TEXT]);
        y += line(rp, paint, y, "Settings...", NULL, tc[TP_TEXT]);
        return y - y0 + 4;
    }
    if (!wx.ok) {
        y += line(rp, paint, y, cfg.place, NULL, tc[TP_TEXT]);
        y += line(rp, paint, y, wproc || !wx.err[0] ? "Weather..." : wx.err, NULL, tc[TP_TEXT]);
        return y - y0 + 4;
    }
    {
        int ic;
        const char *t = wmo_text(wx.code, &ic);
        WORD ih = fh * 2, iw = ih * 5 / 4;
        WORD deg = whole(wx.temp10);
        if (paint) {
            wicon(rp, ox, y, iw, ih, ic, wx.night);
            snprintf(a, sizeof(a), "%ld\xb0%c", (long)deg, wx.fahrenheit ? 'F' : 'C');
            text_right(rp, ox + cw, y + (ih - fh) / 2, a, tc[TP_HI]);
        }
        y += ih + 2;
        y += line(rp, paint, y, t, NULL, tc[TP_TEXT]);
        snprintf(a, sizeof(a), "%ld %s", (long)wx.wind, wx.fahrenheit ? "mph" : "km/h");
        snprintf(b, sizeof(b), "%ld%%", (long)wx.hum);
        y += line(rp, paint, y, a, b, tc[TP_TEXT]);
        y += line(rp, paint, y, wx.name, NULL, tc[TP_TEXT]);
        if (W->style[IT_WEATHER] == 0 && wx.ndays)
            y += draw_days(rp, paint, y);
    }
    return y - y0 + 4;
}

/* ------------------------------------------------------------------ */
/* the machine and the system                                          */

static struct {
    char os[8], rom[12], cpu[12], fpu[8];
    const char *chips, *host;
} sys;

static void read_system(void)
{
    UWORD f = SysBase->AttnFlags, v = 0, r = 0;
    struct Library *vl = OpenLibrary((STRPTR)"version.library", 0);
    UWORD *rom = (UWORD *)0xf8000cUL;       /* the ROM's version and revision */
    if (vl) {
        v = vl->lib_Version;
        r = vl->lib_Revision;
        CloseLibrary(vl);
    }
    switch (v) {
    case 40: strcpy(sys.os, "3.1"); break;
    case 44: strcpy(sys.os, "3.5"); break;
    case 45: strcpy(sys.os, "3.9"); break;
    case 46: strcpy(sys.os, "3.1.4"); break;
    case 47: strcpy(sys.os, "3.2"); break;
    default: snprintf(sys.os, sizeof(sys.os), "%ld.%ld", (long)v, (long)r); break;
    }
    if (rom[0] >= 33 && rom[0] < 100)
        snprintf(sys.rom, sizeof(sys.rom), "%ld.%ld", (long)rom[0], (long)rom[1]);
    else
        snprintf(sys.rom, sizeof(sys.rom), "%ld", (long)SysBase->LibNode.lib_Version);
    if (f & AFF_FPGA)
        strcpy(sys.cpu, "68080");
    else if (f & AFF_68060)
        strcpy(sys.cpu, f & AFF_FPU40 ? "68060" : "68LC060");
    else if (f & AFF_68040)
        strcpy(sys.cpu, f & AFF_FPU40 ? "68040" : "68LC040");
    else {
        strcpy(sys.cpu, f & AFF_68030 ? "68030" : f & AFF_68020 ? "68020" : "68000");
        strcpy(sys.fpu, f & AFF_68882 ? "68882" : f & AFF_68881 ? "68881" : "none");
    }
    sys.chips = (GfxBase->ChipRevBits0 & (GFXF_AA_ALICE | GFXF_AA_LISA)) == (GFXF_AA_ALICE | GFXF_AA_LISA) ? "AGA" :
                GfxBase->ChipRevBits0 & (GFXF_HR_DENISE | GFXF_HR_AGNUS) ? "ECS" : "OCS";
    /* Emu68 (PiStorm) has a device tree, UAE a resource of its own */
    Forbid();
    sys.host = FindName(&SysBase->ResourceList, (STRPTR)"devicetree.resource") ? "Emu68" :
               FindName(&SysBase->ResourceList, (STRPTR)"uae.resource") ? "UAE" : NULL;
    Permit();
}

/* since the start of the Amiga: the E clock counts from there */
static void uptime(char *b, int len)
{
    struct EClockVal ev;
    ULONG hz = ReadEClock(&ev), m;
    m = (ULONG)(((double)ev.ev_hi * 4294967296.0 + ev.ev_lo) / hz / 60);
    if (m >= 1440)
        snprintf(b, len, "%ldd %ldh", (long)(m / 1440), (long)(m / 60 % 24));
    else if (m >= 60)
        snprintf(b, len, "%ldh %ldm", (long)(m / 60), (long)(m % 60));
    else
        snprintf(b, len, "%ldm", (long)m);
}

static int count_tasks(void)
{
    struct Node *n;
    int c = 1;                  /* this one */
    Disable();
    for (n = SysBase->TaskReady.lh_Head; n->ln_Succ; n = n->ln_Succ) c++;
    for (n = SysBase->TaskWait.lh_Head; n->ln_Succ; n = n->ln_Succ) c++;
    Enable();
    return c;
}

static WORD draw_system(struct RastPort *rp, BOOL paint, WORD y)
{
    WORD y0 = y;
    char b[24];
    UWORD p = tc[TP_TEXT];
    if (!sys.os[0])
        read_system();
    y += line(rp, paint, y, "OS", sys.os, p);
    if (W->style[IT_SYSTEM] == 0)
        y += line(rp, paint, y, "ROM", sys.rom, p);
    y += line(rp, paint, y, "CPU", sys.cpu, p);
    if (W->style[IT_SYSTEM] == 0) {
        if (sys.fpu[0])
            y += line(rp, paint, y, "FPU", sys.fpu, p);
        y += line(rp, paint, y, "Chips", sys.chips, p);
        if (sys.host)
            y += line(rp, paint, y, "Host", sys.host, p);
        snprintf(b, sizeof(b), "%ld", (long)count_tasks());
        y += line(rp, paint, y, "Tasks", b, p);
    }
    uptime(b, sizeof(b));
    y += line(rp, paint, y, "Up", b, p);
    return y - y0 + 3;
}

/* ------------------------------------------------------------------ */
/* now playing: AmigaAMP, asked through its ARexx port. It does not
 * answer while it has a requester open, so we never wait for it: the
 * questions go out together, and the next ones only when all of these
 * have come back */

#define AMPPORT "AMIGAAMP"
enum { MQ_STATUS, MQ_TIME, MQ_TITLE, MQ_ARTIST, MQ_FILE, NMQ, MQ_CMD = NMQ };
static const char *mquest[NMQ] = { "STATUS", "GETTIME", "GETTITLE", "GETARTIST", "GETFILENAME" };

static struct MsgPort *mport;
static int mout;                /* messages not back yet */
static ULONG mcmds;             /* buttons pressed while it was busy: bits */
static struct Music {
    BOOL there;                 /* the player runs */
    char state;                 /* 'P'lay, p'A'use, 'S'top */
    LONG total, pos;            /* seconds */
    char title[80], artist[60];
} mu, munew;

static BOOL music_send(const char *cmd, int what)
{
    struct RexxMsg *rm;
    struct MsgPort *p;
    if (!(rm = CreateRexxMsg(mport, NULL, NULL)))
        return FALSE;
    if (!(rm->rm_Args[0] = (STRPTR)CreateArgstring((STRPTR)cmd, strlen(cmd)))) {
        DeleteRexxMsg(rm);
        return FALSE;
    }
    rm->rm_Action = RXCOMM | (what < NMQ ? RXFF_RESULT : 0);
    rm->rm_Args[15] = (STRPTR)(LONG)what;       /* ours: which question */
    Forbid();
    if ((p = FindPort((STRPTR)AMPPORT)))
        PutMsg(p, (struct Message *)rm);
    Permit();
    if (!p) {
        DeleteArgstring((UBYTE *)rm->rm_Args[0]);
        DeleteRexxMsg(rm);
        return FALSE;
    }
    mout++;
    return TRUE;
}

/* once a second, and after a button */
static void music_ask(void)
{
    static const char *cmds[3] = { "PREVIOUS", "PAUSE", "NEXT" };
    int i;
    if (mout)
        return;                 /* it is busy: what we know stays */
    if (!RexxSysBase && !(RexxSysBase = (struct RxsLib *)OpenLibrary((STRPTR)"rexxsyslib.library", 36)))
        return;
    if (!mport && !(mport = CreateMsgPort()))
        return;
    for (i = 0; i < 3; i++)
        if (mcmds & (1 << i))
            music_send(i == 1 && mu.state == 'S' ? "PLAY" : cmds[i], MQ_CMD);
    mcmds = 0;
    memset(&munew, 0, sizeof(munew));
    for (i = 0; i < NMQ; i++)
        if (!music_send(mquest[i], i))
            break;
    if (!mout)
        memset(&mu, 0, sizeof(mu));     /* not running */
}

/* the answers; TRUE when they have all come */
static BOOL music_answers(void)
{
    struct RexxMsg *rm;
    BOOL any = FALSE;
    while (mport && (rm = (struct RexxMsg *)GetMsg(mport))) {
        LONG what = (LONG)rm->rm_Args[15];
        const char *r = what < NMQ && rm->rm_Result1 == 0 ? (const char *)rm->rm_Result2 : NULL;
        any = TRUE;
        mout--;
        rm->rm_Args[15] = NULL;
        if (r) {
            switch (what) {
            case MQ_STATUS:
                munew.there = TRUE;
                munew.state = r[0] == 'P' && r[1] == 'L' ? 'P' : r[0] == 'P' ? 'A' : 'S';
                break;
            case MQ_TIME: {
                long t = 0, p = 0;
                sscanf(r, "%ld %ld", &t, &p);
                munew.total = t;
                munew.pos = p;
                break;
            }
            case MQ_TITLE:
                strncpy(munew.title, r, sizeof(munew.title) - 1);
                break;
            case MQ_ARTIST:
                strncpy(munew.artist, r, sizeof(munew.artist) - 1);
                break;
            case MQ_FILE:
                if (!munew.title[0]) {  /* no tag: the file's name, without .mp3 */
                    char *dot;
                    strncpy(munew.title, (char *)FilePart((STRPTR)r), sizeof(munew.title) - 1);
                    if ((dot = strrchr(munew.title, '.')) && dot != munew.title && strlen(dot) <= 5)
                        *dot = 0;
                }
                break;
            }
            DeleteArgstring((UBYTE *)r);
        }
        DeleteArgstring((UBYTE *)rm->rm_Args[0]);
        rm->rm_Args[0] = NULL;
        DeleteRexxMsg(rm);
    }
    if (!any || mout)
        return FALSE;
    mu = munew;
    return TRUE;
}

static void music_stop(void)
{
    int i;
    for (i = 0; mout && i < 40; i++) {
        music_answers();
        if (mout)
            Delay(5);
    }
    if (mout) {
        /* it still holds our messages: leave them and the port to it,
         * and signal nobody when they come back */
        Forbid();
        mport->mp_Flags = PA_IGNORE;
        mport->mp_SigTask = NULL;
        Permit();
        return;
    }
    if (mport)
        DeleteMsgPort(mport);
    mport = NULL;
    if (RexxSysBase)
        CloseLibrary((struct Library *)RexxSysBase);
    RexxSysBase = NULL;
}

/* how many characters of s fit in the width, whole words if possible */
static int fit_words(struct RastPort *rp, const char *s)
{
    int n = strlen(s), k;
    while (n > 1 && TextLength(rp, (STRPTR)s, n) > cw)
        n--;
    if (s[n]) {
        for (k = n; k > 0 && s[k] != ' '; k--)
            ;
        if (k > n / 3)
            n = k;
    }
    return n;
}

/* a triangle that points to the right (d 1) or to the left (d -1) */
static void arrow(struct RastPort *rp, WORD x, WORD y, WORD h, WORD d)
{
    WORD i;
    for (i = 0; i <= h / 2; i++) {
        Move(rp, x + d * i, y + i);
        Draw(rp, x + d * i, y + h - 1 - i);
    }
}

static WORD draw_music(struct RastPort *rp, BOOL paint, WORD y)
{
    WORD y0 = y, i, h, bw;
    char t[80], a[24];
    const char *s = mu.title;
    if (!mu.there || !s[0])
        y += line(rp, paint, y, mu.there ? "Nothing playing" : "No player", NULL, tc[TP_TEXT]);
    else {
        /* the title, on two lines when it is long */
        for (i = 0; i < 2 && *s; i++) {
            int n = i == 0 ? fit_words(rp, s) : (int)strlen(s);
            memcpy(t, s, n);
            t[n] = 0;
            y += line(rp, paint, y, t, NULL, tc[TP_HI]);
            for (s += n; *s == ' '; s++)
                ;
        }
        if (mu.artist[0])
            y += line(rp, paint, y, mu.artist, NULL, tc[TP_TEXT]);
        if (W->style[IT_MUSIC] == 0 && mu.total > 0) {
            snprintf(a, sizeof(a), "%ld:%02ld", (long)(mu.pos / 60), (long)(mu.pos % 60));
            snprintf(t, sizeof(t), "%ld:%02ld", (long)(mu.total / 60), (long)(mu.total % 60));
            y += line(rp, paint, y, a, t, tc[TP_TEXT]);
            if (paint)
                bar(rp, y, mu.pos > mu.total ? mu.total : mu.pos, mu.total, tc[TP_OK]);
            y += BAR_H + 3;
        }
    }
    if (mu.there) {
        /* previous, play or pause, next */
        h = fh + 6;
        bw = (cw - 4) / 3;
        if (bw > 40)
            bw = 40;
        if (paint) {
            WORD bx = ox + (cw - 3 * bw - 4) / 2, ih = (h - 6) | 1, iy = y + (h - ih) / 2, iw = ih / 2;
            W->btx = bx;
            W->bty = y;
            W->btw = bw;
            W->bth = h;
            for (i = 0; i < 3; i++) {
                WORD x = bx + i * (bw + 2), cx = x + bw / 2;
                SetAPen(rp, tc[TP_TRACK]);
                RectFill(rp, x, y, x + bw - 1, y + h - 1);
                SetAPen(rp, tc[TP_HI]);
                if (i == 0) {
                    arrow(rp, cx + iw / 2, iy, ih, -1);
                    RectFill(rp, cx - iw / 2 - 2, iy, cx - iw / 2 - 1, iy + ih - 1);
                } else if (i == 2) {
                    arrow(rp, cx - iw / 2, iy, ih, 1);
                    RectFill(rp, cx + iw / 2 + 1, iy, cx + iw / 2 + 2, iy + ih - 1);
                } else if (mu.state == 'P') {
                    RectFill(rp, cx - 3, iy, cx - 2, iy + ih - 1);
                    RectFill(rp, cx + 1, iy, cx + 2, iy + ih - 1);
                } else
                    arrow(rp, cx - iw / 2, iy, ih, 1);
            }
        }
        y += h + 2;
    }
    return y - y0 + 3;
}

/* the network settings: ZorroNet, installed next to ZorroMeter */
static void open_zorronet(void)
{
    char cmd[300];
    BPTR nil, l = Lock((STRPTR)"PROGDIR:ZorroNet", SHARED_LOCK);
    if (!l)
        return;
    /* the full path: PROGDIR: is ours, not the new process's */
    cmd[0] = '"';
    if (!NameFromLock(l, (STRPTR)cmd + 1, sizeof(cmd) - 3)) {
        UnLock(l);
        return;
    }
    UnLock(l);
    strcat(cmd, "\"");
    nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
    if (SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, 0, SYS_Asynch, TRUE,
                   NP_StackSize, 16384, TAG_DONE) == -1 && nil)
        Close(nil);
}

/* a click on a music button? */
static BOOL music_click(WORD x, WORD y)
{
    int i;
    if (!W->btw || collapsed || y < W->bty || y >= W->bty + W->bth)
        return FALSE;
    for (i = 0; i < 3; i++) {
        WORD bx = W->btx + i * (W->btw + 2);
        if (x >= bx && x < bx + W->btw) {
            mcmds |= 1 << i;
            music_ask();
            return TRUE;
        }
    }
    return FALSE;
}

/* draws the meters (paint) or only measures them; the height */
static WORD render(struct RastPort *rp, BOOL paint)
{
    WORD y = oy;
    char a[48];
    int i, k;

    if (paint)
        W->btw = W->nety0 = W->nety1 = 0;
    SetFont(rp, font);
    SetDrMd(rp, JAM1);
    tcol = 0;
    trow_h = 0;
    tcols = (cw + 4) / (64 + 4);
    if (tcols < 1)
        tcols = 1;
    for (k = 0; k < NIT; k++) {
        if (!shown[order[k]])
            continue;
        istyle = W->style[order[k]];
        switch (order[k]) {
        case IT_CLOCK:
            y += tile_flush();
            y += draw_clock(rp, paint, y);
            break;
        case IT_WEATHER:
            y += tile_flush();
            y += draw_weather(rp, paint, y);
            break;
        case IT_MUSIC:
            y += tile_flush();
            y += draw_music(rp, paint, y);
            break;
        case IT_SYSTEM:
            y += tile_flush();
            y += draw_system(rp, paint, y);
            break;
        case IT_CPU:
            if (cpuload >= 0) {
                snprintf(a, sizeof(a), "%d%%", cpuload);
                y += meter(rp, paint, y, "CPU", a, cpuload, 100, &hcpu, 100, level_pen(cpuload));
            }
            break;
        case IT_CHIP: {
            ULONG cf = AvailMem(MEMF_CHIP) / 1024, ct = AvailMem(MEMF_CHIP | MEMF_TOTAL) / 1024;
            if (ct) {
                fmt_short(a, sizeof(a), cf);
                y += meter(rp, paint, y, "Chip", a, ct - cf, ct, &hchip, 100, limit_pen((ct - cf) * 100 / ct, AL_MEM));
            }
            break;
        }
        case IT_FAST: {
            ULONG ff = AvailMem(MEMF_FAST) / 1024, ft = AvailMem(MEMF_FAST | MEMF_TOTAL) / 1024;
            if (ft) {
                fmt_short(a, sizeof(a), ff);
                y += meter(rp, paint, y, "Fast", a, ft - ff, ft, &hfast, 100,
                           limit_pen((ULONG)((double)(ft - ff) * 100 / ft), AL_MEM));
            }
            break;
        }
        case IT_DISKS:
            for (i = 0; i < nvols; i++) {
                struct Vol *v = &vols[i];
                ULONG pct = v->total ? (ULONG)((double)v->used * 100 / v->total) : 0;
                fmt_short(a, sizeof(a), v->total - v->used);
                y += meter(rp, paint, y, v->name, a, v->used, v->total, NULL, 0, v->full ? level_pen(pct) : limit_pen(pct, AL_DISK));
            }
            y += 2;
            break;
        case IT_NET:
            if (paint)
                W->nety0 = y;
            if (!nifs)
                y += line(rp, paint, y, netmsg[0] ? netmsg : "Network...", NULL, tc[TP_TEXT]);
            for (i = 0; i < nifs; i++) {
                struct NetIf *f = &ifs[i];
                BOOL up = f->state == SM_Up || f->state == SM_Online;
                if (paint && f->wireless && f->signal && up)
                    signal_bars(rp, y, f->signal);
                y += line(rp, paint, y, f->name, NULL, up ? tc[TP_HI] : tc[TP_TEXT]);
                if (f->wireless && f->ssid[0] && up)
                    y += line(rp, paint, y, f->ssid, NULL, tc[TP_TEXT]);
                y += line(rp, paint, y, up ? (f->addr[0] ? f->addr : "no address") : "offline", NULL,
                          tc[TP_TEXT]);
                if (up && f->havebytes) {
                    ULONG peak = hpeak(&f->hin, 1024);
                    char o[16];
                    fmt_rate(a, sizeof(a), f->ratein);
                    y += meter(rp, paint, y, "In", a, f->ratein, peak, &f->hin, peak, tc[TP_OK]);
                    fmt_rate(o, sizeof(o), f->rateout);
                    y += line(rp, paint, y, "Out", o, tc[TP_TEXT]);
                }
                y += 2;
            }
            if (paint)
                W->nety1 = y;
            break;
        }
    }
    y += tile_flush();
    if (y == oy)
        y += line(rp, paint, y, "ZorroMeter", NULL, tc[TP_TEXT]);
    return y - oy;
}

static int rows_height(void)
{
    WORD sox = ox, soy = oy, scw = cw, h;
    ox = oy = 0;
    cw = W->width - 2 * PAD;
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

/* round corners: how far in each of the first rows starts */
#define CR 6
static const UBYTE cins[CR] = { 4, 2, 1, 1, 0, 0 };
static BOOL rleft, rright;

static WORD inset(WORD y, WORD h, BOOL side)
{
    if (!side)
        return 0;
    if (y < CR)
        return cins[y];
    if (y >= h - CR)
        return cins[h - 1 - y];
    return 0;
}

/* the edge of the widget, round or square */
static void frame(struct RastPort *rp, WORD w, WORD h)
{
    WORD y;
    for (y = 0; y < h; y++) {
        WORD l = inset(y, h, rleft), r = w - 1 - inset(y, h, rright), le = l, re = r;
        if (y == 0 || y == h - 1) {
            SetAPen(rp, y ? tc[TP_EDGE2] : tc[TP_EDGE]);
            Move(rp, l, y);
            Draw(rp, r, y);
            continue;
        }
        /* the curve: from this row's start to the next one's */
        if (y < CR) {
            le = inset(y - 1, h, rleft) - 1;
            re = w - inset(y - 1, h, rright);
        } else if (y >= h - CR) {
            le = inset(y + 1, h, rleft) - 1;
            re = w - inset(y + 1, h, rright);
        }
        if (le < l) le = l;
        if (re > r) re = r;
        SetAPen(rp, y >= h - CR && rleft ? tc[TP_EDGE2] : tc[TP_EDGE]);
        Move(rp, l, y);
        Draw(rp, le, y);
        SetAPen(rp, y < CR && rright ? tc[TP_EDGE] : tc[TP_EDGE2]);
        Move(rp, re, y);
        Draw(rp, r, y);
    }
}

static void draw(void)
{
    struct RastPort *rp;
    WORD fw, need;

    if (!win)
        return;
    use_theme(W->theme);
    if (widget && win->Width <= HANDLE_W + 1) {
        /* Auto-Hide: only the edge of the bar */
        rp = win->RPort;
        SetAPen(rp, tc[TP_TRACK]);
        RectFill(rp, 0, 0, win->Width - 1, win->Height - 1);
        bevel(rp, 0, 0, win->Width, win->Height);
        return;
    }
    /* the whole bar, as wide as it is when it is out */
    fw = widget ? W->width : win->Width;
    need = rows_height() + (widget ? 2 * PAD : win->BorderTop + win->BorderBottom + 4);
    if (need < win->Height)
        need = win->Height;
    if (!back_buffer(fw, need))
        return;
    rp = &brp;
    cw = W->width - 2 * PAD;
    ox = widget ? PAD : win->BorderLeft + PAD;
    oy = widget ? PAD : win->BorderTop + 2;
    SetAPen(rp, tc[TP_BG]);
    RectFill(rp, 0, 0, fw - 1, need - 1);
    render(rp, TRUE);
    if (widget) {
        WORD h = win->Height, y;
        BOOL round = W->round && !W->autohide && h > 2 * CR + 2 && win->Width == fw;
        rleft = round && win->LeftEdge > 0;
        rright = round && win->LeftEdge + win->Width < scr->Width;
        frame(rp, fw, h);
        if (!rleft && !rright)
            /* while it slides, the right part of it */
            BltBitMapRastPort(bb, fw - win->Width > 0 ? fw - win->Width : 0, 0, win->RPort, 0, 0,
                              win->Width < fw ? win->Width : fw, h, 0xc0);
        else {
            /* the corners stay as they were: what is under the widget */
            BltBitMapRastPort(bb, 0, CR, win->RPort, 0, CR, fw, h - 2 * CR, 0xc0);
            for (y = 0; y < CR; y++) {
                WORD l = inset(y, h, rleft), r = fw - inset(y, h, rright);
                BltBitMapRastPort(bb, l, y, win->RPort, l, y, r - l, 1, 0xc0);
                BltBitMapRastPort(bb, l, h - 1 - y, win->RPort, l, h - 1 - y, r - l, 1, 0xc0);
            }
        }
    } else
        BltBitMapRastPort(bb, win->BorderLeft, win->BorderTop, win->RPort, win->BorderLeft, win->BorderTop,
                          win->Width - win->BorderLeft - win->BorderRight,
                          win->Height - win->BorderTop - win->BorderBottom, 0xc0);
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

/* the menu, made with plain Intuition structures: GadTools'
 * GetVisualInfo() was seen to hang here (why: visinfo.h) */
#define NITEMS 13
enum { MI_BARS, MI_GAUGES, MI_GRAPHS, MI_RINGS, MI_AUTOHIDE, MI_SETTINGS, MI_ALERTS, MI_NEWW, MI_REMW,
       MI_ONLINE, MI_OFFLINE, MI_ABOUT, MI_QUIT };
static const char *itemtext[NITEMS] = { "All Bars", "All Gauges", "All Graphs", "All Rings",
                                        "Auto-Hide", "Settings...", "Alerts...", "Add Widget        \xbb", "Remove Widget",
                                        "Network Online", "Network Offline", "About...", "Quit" };
static struct Menu menu0;
static struct MenuItem items[NITEMS];
static struct IntuiText itexts[NITEMS];
/* Add Widget: a copy of this one, or one meter on its own */
#define NSUB (NIT + 1)
static struct MenuItem subitems[NSUB];
static struct IntuiText subtexts[NSUB];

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
        if (i == MI_AUTOHIDE || i == MI_NEWW || i == MI_ONLINE || i == MI_ABOUT)
            y += 4;                                 /* gaps between the groups */
        m->NextItem = i < NITEMS - 1 ? &items[i + 1] : NULL;
        m->LeftEdge = 0;
        m->TopEdge = y;
        m->Width = w;
        m->Height = h;
        m->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
        if (i == MI_AUTOHIDE)
            m->Flags |= CHECKIT | MENUTOGGLE | (W->autohide ? CHECKED : 0);
        if (i == MI_QUIT) {
            m->Flags |= COMMSEQ;
            m->Command = 'Q';
        }
        m->ItemFill = t;
        y += h;
    }
    {
        WORD sw = TextLength(&rp, (STRPTR)"A Copy of This One", 18);
        for (i = 0; i < NIT; i++) {
            WORD l = TextLength(&rp, (STRPTR)itemname[i], strlen(itemname[i]));
            if (l > sw) sw = l;
        }
        sw += 16;
        for (i = 0; i < NSUB; i++) {
            struct IntuiText *t = &subtexts[i];
            struct MenuItem *m = &subitems[i];
            *t = itexts[MI_NEWW];
            t->LeftEdge = 6;
            t->IText = (UBYTE *)(i ? itemname[i - 1] : "A Copy of This One");
            m->NextItem = i < NSUB - 1 ? &subitems[i + 1] : NULL;
            m->LeftEdge = w - 12;
            m->TopEdge = i * h + (i ? 4 : 0);
            m->Width = sw;
            m->Height = h;
            m->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
            m->ItemFill = t;
        }
        items[MI_NEWW].SubItem = &subitems[0];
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

/* the one menu strip is shared by the widgets: it shows the Auto-Hide
 * of the one that is active */
static void sync_menu(void)
{
    if (win)
        ClearMenuStrip(win);
    items[MI_AUTOHIDE].Flags = (items[MI_AUTOHIDE].Flags & ~CHECKED) | (W->autohide ? CHECKED : 0);
    if (win)
        ResetMenuStrip(win, menus);
}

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
    WORD h, wdt = W->width;
    widget = cfg.mode == 2 || (cfg.mode == 0 && zorro_desktop());
    h = rows_height() + (widget ? 2 * PAD : 0);
    collapsed = FALSE;
    if (savex < 0 || savey < 0) {
        /* docked at the right edge, under the title bar */
        savex = scr->Width - wdt - (widget ? 0 : 24);
        savey = scr->BarHeight + 1;
    }
    if (widget && W->autohide)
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
            WA_BackFill, (ULONG)LAYERS_NOBACKFILL,
            WA_ReportMouse, TRUE,
            WA_NewLookMenus, TRUE,
            WA_ScreenTitle, (ULONG)"ZorroMeter " VERSION,
            WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_MENUPICK | IDCMP_REFRESHWINDOW |
                      IDCMP_VANILLAKEY | IDCMP_NEWSIZE | IDCMP_ACTIVEWINDOW,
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
                      IDCMP_MOUSEBUTTONS | IDCMP_ACTIVEWINDOW | IDCMP_NEWSIZE,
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
    {
        WORD top = win->TopEdge, x = win->LeftEdge;
        WORD ww = widget ? (collapsed ? HANDLE_W : W->width) : W->width + win->BorderLeft + win->BorderRight;
        if (want == win->Height && ww == win->Width)
            return;
        /* the corners would carry what was under them before */
        if (widget && W->round && !W->autohide)
            W->reshape = 3;
        if (top + want > scr->Height)
            top = scr->Height - want;
        if (top < scr->BarHeight + 1)
            top = scr->BarHeight + 1;
        /* docked at the right edge: it stays there */
        if (widget && (collapsed || W->autohide || win->LeftEdge + win->Width >= scr->Width))
            x = scr->Width - ww;
        if (x + ww > scr->Width)
            x = scr->Width - ww;
        if (x < 0)
            x = 0;
        ChangeWindowBox(win, x, top, ww, want);
    }
}

static void set_width(int w)
{
    if (w < 70) w = 70;
    if (w > 240) w = 240;
    W->width = w;
    fit();
}

/* Auto-Hide: the bar slides out of the right edge, or back into it */
static void slide(BOOL out)
{
    WORD from = win->Width, to = out ? W->width : HANDLE_W, s, top = win->TopEdge, h = win->Height;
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
    WORD mx = scr->MouseX, my = scr->MouseY;
    BOOL in = mx >= win->LeftEdge && mx < win->LeftEdge + win->Width &&
              my >= win->TopEdge && my < win->TopEdge + win->Height;
    if (collapsed) {
        if (in) {
            slide(TRUE);
            W->away = 0;
        }
    } else if (in)
        W->away = 0;
    else if (++W->away >= 6) {          /* a little more than a second */
        slide(FALSE);
        W->away = 0;
    }
}

static struct Widget *sW;
static struct Window *swin;

static BOOL open_all(void)
{
    int i, n = 0;
    for (i = 0; i < nwg; i++) {
        W = &wgs[i];
        if (open_win())
            n++;
    }
    W = &wgs[0];
    return n > 0;
}

static void close_all(void)
{
    int i;
    for (i = 0; i < nwg; i++) {
        W = &wgs[i];
        close_win();
    }
    W = &wgs[0];
}

static void save_pos(void);
static void close_settings(void);

/* a copy of this widget, or (only >= 0) a widget with that one meter,
 * to the left of it */
static void new_widget(int only)
{
    struct Widget *o = W, *n;
    if (nwg >= MAXWG) {
        DisplayBeep(scr);
        return;
    }
    n = &wgs[nwg];
    *n = *o;
    n->w_win = NULL;
    n->w_collapsed = n->dragging = FALSE;
    n->autohide = FALSE;
    n->away = 0;
    if (only >= 0) {
        int k;
        for (k = 0; k < NIT; k++)
            n->w_shown[k] = k == only;
        n->width = 100;
    }
    /* to the left of all the others, so that it covers none */
    {
        int k;
        WORD minx = scr->Width;
        for (k = 0; k < nwg; k++)
            if (wgs[k].w_win && wgs[k].w_win->LeftEdge < minx)
                minx = wgs[k].w_win->LeftEdge;
        n->w_x = minx - n->width - 8;
        n->w_y = scr->BarHeight + 1;
        if (n->w_x < 0) {
            n->w_x = 0;
            n->w_y = scr->BarHeight + 1 + (nwg - 1) * 24;
        }
    }
    nwg++;
    W = n;
    if (open_win())
        save_pos();
    else
        nwg--;
}

/* TRUE: it went */
static BOOL remove_widget(void)
{
    int i = W - wgs;
    if (nwg <= 1) {
        DisplayBeep(scr);
        return FALSE;
    }
    if (swin && sW == W)
        close_settings();
    close_win();
    memmove(&wgs[i], &wgs[i + 1], (nwg - i - 1) * sizeof(struct Widget));
    nwg--;
    if (sW && sW > W)
        sW--;
    W = &wgs[0];
    save_pos();
    return TRUE;
}

static void about(void)
{
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"ZorroMeter",
        (UBYTE *)"ZorroMeter " VERSION "\nPart of Zorro by DeltaSoft\n\n"
                 "CPU: %s\nNetwork: %s",
        (UBYTE *)"OK" };
    char c[40];
    snprintf(c, sizeof(c), "%s", shown[IT_CPU] ? "measured (CPU=NO turns it off)" : "off");
    EasyRequest(win, &es, NULL, (ULONG)c,
                (ULONG)(!SocketBase ? "no TCP/IP stack" : stack.name));
}

/* ------------------------------------------------------------------ */
/* Settings of one widget: which meters, in which order, each one's
 * look, the width, Auto-Hide; and the place for the weather. Changes
 * show at once; Cancel puts back what was there. */

enum { SG_LIST = 1, SG_UP, SG_DOWN, SG_SHOW, SG_LOOK, SG_WIDTH, SG_PLACE, SG_FAHR,
       SG_AUTOHIDE, SG_SAVE, SG_CANCEL, SG_THEME, SG_ROUND };

static struct Gadget *sglist, *g_list, *g_place, *g_look, *g_ah;
static APTR vi;
static struct List slist;
static struct Node snodes[NIT];
static char snames[NIT][40];
static LONG ssel = -1;
static struct Widget sback;     /* for Cancel */
static char sbplace[48];
static BOOL sbfahr;
static char stitle[40];

static const char *lk_meter[] = { "Bars", "Gauges", "Graphs", "Rings", NULL };
static const char *lk_clock[] = { "Digital", "Analog", "Big", NULL };
static const char *lk_weather[] = { "3 days", "Today", NULL };

static const char *lk_system[] = { "All", "Short", NULL };

static const char **look_labels(int it)
{
    return it == IT_SYSTEM || it == IT_MUSIC ? lk_system : it == IT_CLOCK ? lk_clock : it == IT_WEATHER ? lk_weather : lk_meter;
}

static void set_width(int w);
static void sync_menu(void);
static void save_pos(void);
static void fit(void);
static void draw(void);
static void slide(BOOL out);

static void s_labels(void)
{
    int k;
    if (swin)
        GT_SetGadgetAttrs(g_list, swin, NULL, GTLV_Labels, ~0, TAG_DONE);
    NewList(&slist);
    for (k = 0; k < NIT; k++) {
        int it = order[k];
        snprintf(snames[k], sizeof(snames[k]), "%s %s (%s)", shown[it] ? "[x]" : "[ ]", itemname[it],
                 look_labels(it)[W->style[it]]);
        snodes[k].ln_Name = snames[k];
        AddTail(&slist, &snodes[k]);
    }
    if (swin)
        GT_SetGadgetAttrs(g_list, swin, NULL, GTLV_Labels, (ULONG)&slist, GTLV_Selected, ssel,
                          GTLV_MakeVisible, ssel >= 0 ? ssel : 0, TAG_DONE);
}

/* the Look gadget follows the meter picked in the list */
static void s_look(void)
{
    int it = ssel >= 0 ? order[ssel] : IT_CPU;
    if (swin)
        GT_SetGadgetAttrs(g_look, swin, NULL, GTCY_Labels, (ULONG)look_labels(it), GTCY_Active, W->style[it],
                          GA_Disabled, ssel < 0, TAG_DONE);
}

static BOOL anyshow(int it);

/* is anything using these readings? */
static BOOL need(int it)
{
    return anyshow(it) || (it == IT_DISKS && al[AL_DISK].on) ||
           (it == IT_WEATHER && al[AL_RAIN].on);
}

/* ------------------------------------------------------------------ */
/* alerts: a rule fires when its reading stays over the limit for a few
 * checks, then keeps quiet until the reading is well below it again, and
 * speaks at most once in a quarter of an hour */

struct Rule { UBYTE count; BOOL active; ULONG last; };
#define AL_AGAIN (15 * 60)
#define AL_BACK  5              /* how far below the limit it must fall */

static struct Rule rchip, rfast;
static struct DRule { char name[32]; struct Rule r; } rdisk[MAXVOL];
static struct { char name[24]; BOOL up; UBYTE down; } rnet[MAXIF];
static ULONG netquiet;          /* until then we take the network down ourselves */
static ULONG upsecs;            /* seconds since we started */
static char rainday[12];        /* the rain was told on this day */

#define MAXMSG  4
#define MSGSECS 20
static struct Msg { char a[40], b[60]; WORD secs; } msgs[MAXMSG];
static int nmsg;
static struct Window *awin;

static void close_msgs(void)
{
    if (awin)
        CloseWindow(awin);
    awin = NULL;
}

/* the messages, in a window at the top right that never takes the
 * keyboard; a click puts it away, and so does time */
static void show_msgs(void)
{
    WORD w = 0, h, i, y;
    struct RastPort *rp;
    close_msgs();
    if (!nmsg)
        return;
    for (i = 0; i < nmsg; i++) {
        WORD a = TextLength(&mrp, (STRPTR)msgs[i].a, strlen(msgs[i].a));
        WORD b = TextLength(&mrp, (STRPTR)msgs[i].b, strlen(msgs[i].b));
        if (a > w) w = a;
        if (b > w) w = b;
    }
    w += 22;
    if (w > scr->Width)
        w = scr->Width;
    h = nmsg * (2 * fh + 8) + 4;
    awin = OpenWindowTags(NULL,
        WA_PubScreen, (ULONG)scr,
        WA_Left, scr->Width - w > 8 ? scr->Width - w - 8 : 0, WA_Top, scr->BarHeight + 6,
        WA_Width, w, WA_Height, h,
        WA_Borderless, TRUE, WA_SmartRefresh, TRUE, WA_NoCareRefresh, TRUE,
        WA_Activate, FALSE, WA_RMBTrap, TRUE,
        WA_ScreenTitle, (ULONG)"ZorroMeter " VERSION,
        WA_IDCMP, IDCMP_MOUSEBUTTONS,
        TAG_DONE);
    if (!awin)
        return;
    rp = awin->RPort;
    use_theme(wgs[0].theme);
    SetFont(rp, font);
    SetDrMd(rp, JAM1);
    SetAPen(rp, tc[TP_BG]);
    RectFill(rp, 0, 0, w - 1, h - 1);
    SetAPen(rp, tc[TP_CRIT]);
    RectFill(rp, 2, 2, 7, h - 3);
    bevel(rp, 0, 0, w, h);
    for (i = 0, y = 5; i < nmsg; i++, y += 2 * fh + 8) {
        char t[60];
        strcpy(t, msgs[i].a);
        trunc_to(rp, t, w - 18);
        text(rp, 13, y, t, tc[TP_HI]);
        strcpy(t, msgs[i].b);
        trunc_to(rp, t, w - 18);
        text(rp, 13, y + fh + 2, t, tc[TP_TEXT]);
    }
}

static void say(const char *a, const char *b)
{
    if (nmsg == MAXMSG) {       /* the oldest makes room */
        memmove(&msgs[0], &msgs[1], (MAXMSG - 1) * sizeof(msgs[0]));
        nmsg--;
    }
    strncpy(msgs[nmsg].a, a, sizeof(msgs[0].a) - 1);
    strncpy(msgs[nmsg].b, b, sizeof(msgs[0].b) - 1);
    msgs[nmsg].a[sizeof(msgs[0].a) - 1] = 0;
    msgs[nmsg].b[sizeof(msgs[0].b) - 1] = 0;
    msgs[nmsg++].secs = MSGSECS;
    show_msgs();
}

/* once a second; messages wait while another screen is in front */
static void age_msgs(void)
{
    int i, k = 0;
    if (!nmsg || IntuitionBase->FirstScreen != scr)
        return;
    for (i = 0; i < nmsg; i++)
        if (--msgs[i].secs > 0)
            msgs[k++] = msgs[i];
    if (k != nmsg) {
        nmsg = k;
        show_msgs();
    }
}

/* TRUE: say it now */
static BOOL rule(struct Rule *r, WORD v, WORD limit, UBYTE times)
{
    if (v >= limit) {
        if (r->count < times)
            r->count++;
    } else {
        r->count = 0;
        if (v < limit - AL_BACK)
            r->active = FALSE;
    }
    if (r->count >= times && !r->active) {
        r->active = TRUE;
        if (!r->last || upsecs - r->last >= AL_AGAIN) {
            r->last = upsecs ? upsecs : 1;
            return TRUE;
        }
    }
    return FALSE;
}

static void check_mem(struct Rule *r, ULONG type, const char *name)
{
    ULONG t = AvailMem(type | MEMF_TOTAL) / 1024, fr = AvailMem(type) / 1024;
    char b[60], n[16], a[40];
    WORD pct;
    if (!t)
        return;
    pct = (WORD)((double)(t - fr) * 100 / t);
    if (rule(r, pct, al[AL_MEM].limit, 5)) {
        fmt_short(n, sizeof(n), fr);
        snprintf(a, sizeof(a), "%s memory almost full", name);
        snprintf(b, sizeof(b), "%ld%% in use, %s free", (long)pct, n);
        say(a, b);
    }
}

/* after read_disks(): each volume has a rule of its own, by name */
static void check_disks(void)
{
    int i, k, fre;
    for (k = 0; k < MAXVOL; k++) {      /* the ones that went away */
        for (i = 0; i < nvols; i++)
            if (!strcmp(vols[i].name, rdisk[k].name))
                break;
        if (i == nvols)
            memset(&rdisk[k], 0, sizeof(rdisk[k]));
    }
    for (i = 0; i < nvols; i++) {
        struct Vol *v = &vols[i];
        WORD pct = v->total ? (WORD)((double)v->used * 100 / v->total) : 0;
        if (v->full)
            continue;
        for (k = 0, fre = -1; k < MAXVOL; k++) {
            if (!strcmp(rdisk[k].name, v->name))
                break;
            if (!rdisk[k].name[0] && fre < 0)
                fre = k;
        }
        if (k == MAXVOL) {
            if (fre < 0)
                continue;
            k = fre;
            strcpy(rdisk[k].name, v->name);
        }
        if (rule(&rdisk[k].r, pct, al[AL_DISK].limit, 2)) {
            char a[60], b[60], n[16];
            fmt_short(n, sizeof(n), v->total - v->used);
            snprintf(a, sizeof(a), "%s: almost full", v->name);
            snprintf(b, sizeof(b), "%ld%% in use, %s free", (long)pct, n);
            say(a, b);
        }
    }
}

/* an interface that was online and no longer is */
static void check_net(void)
{
    int i, k, fre;
    for (i = 0; i < nifs; i++) {
        BOOL up = ifs[i].state == SM_Up || ifs[i].state == SM_Online;
        for (k = 0, fre = -1; k < MAXIF; k++) {
            if (!strcmp(rnet[k].name, ifs[i].name))
                break;
            if (!rnet[k].name[0] && fre < 0)
                fre = k;
        }
        if (k == MAXIF) {
            if (fre < 0)
                continue;
            k = fre;
            strcpy(rnet[k].name, ifs[i].name);
        }
        if (up) {
            rnet[k].up = TRUE;
            rnet[k].down = 0;
        } else if (rnet[k].up && ++rnet[k].down >= 3) {
            rnet[k].up = FALSE;
            rnet[k].down = 0;
            if (al[AL_NET].on && upsecs >= netquiet) {
                char a[40];
                snprintf(a, sizeof(a), "Network: %s", ifs[i].name);
                say(a, "The connection was lost");
            }
        }
    }
}

/* when the weather came: at most once a day */
static void check_rain(void)
{
    struct DateTime dt;
    char day[12];
    int i;
    if (!al[AL_RAIN].on || !wx.ok)
        return;
    memset(&dt, 0, sizeof(dt));
    DateStamp(&dt.dat_Stamp);
    dt.dat_Format = FORMAT_INT;
    dt.dat_StrDate = (STRPTR)day;
    DateToStr(&dt);
    if (!strcmp(day, rainday))
        return;
    for (i = 0; i < 4; i++)
        if (wx.rain[i] >= al[AL_RAIN].limit) {
            char b[60];
            if (i)
                snprintf(b, sizeof(b), "%ld%% chance in about %ld h", (long)wx.rain[i], (long)i);
            else
                snprintf(b, sizeof(b), "%ld%% chance now", (long)wx.rain[i]);
            say("Rain expected", b);
            strcpy(rainday, day);
            return;
        }
}

/* the Alerts window */
enum { AG_ON = 1, AG_LIMIT = 10, AG_TEST = 20, AG_SAVE, AG_CANCEL };
static struct Window *alwin;
static struct Gadget *alglist;
static struct { BOOL on; WORD limit; } alback[NAL];

static void close_alerts(void)
{
    if (!alwin)
        return;
    CloseWindow(alwin);
    alwin = NULL;
    FreeGadgets(alglist);
    alglist = NULL;
}

static void open_alerts(void)
{
    static const char *lab[NAL] = { "Memory in use, %", "Disk in use, %", "Connection lost",
                                    "Rain in 3 hours, %" };
    struct NewGadget ng;
    struct Gadget *g;
    WORD bh = fh + 6, lw = 0, bw, x0, iw, i, wh, wt;
    if (alwin) {
        WindowToFront(alwin);
        ActivateWindow(alwin);
        return;
    }
    if (!vi && !(vi = visual_info(scr)))
        return;
    memcpy(alback, al, sizeof(alback));
    for (i = 0; i < NAL; i++) {
        WORD l = TextLength(&mrp, (STRPTR)lab[i], strlen(lab[i]));
        if (l > lw) lw = l;
    }
    lw += 12;
    bw = TextLength(&mrp, (STRPTR)"Cancel", 6) + 24;
    iw = lw + bh + 8 + 130 + TextLength(&mrp, (STRPTR)" 100", 4) + 4;
    if (iw < 3 * bw + 16)
        iw = 3 * bw + 16;
    x0 = scr->WBorLeft + 8;
    g = CreateContext(&alglist);
    memset(&ng, 0, sizeof(ng));
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = scr->Font;
    ng.ng_TopEdge = scr->WBorTop + scr->Font->ta_YSize + 1 + 8;
    ng.ng_Height = bh;
    for (i = 0; i < NAL; i++) {
        ng.ng_LeftEdge = x0 + lw;
        ng.ng_Width = bh;
        ng.ng_GadgetText = (UBYTE *)lab[i];
        ng.ng_Flags = PLACETEXT_LEFT;
        ng.ng_GadgetID = AG_ON + i;
        g = CreateGadget(CHECKBOX_KIND, g, &ng, GTCB_Checked, al[i].on, GTCB_Scaled, TRUE, TAG_DONE);
        if (i != AL_NET) {
            ng.ng_LeftEdge = x0 + lw + bh + 8;
            ng.ng_Width = 130;
            ng.ng_GadgetText = NULL;
            ng.ng_GadgetID = AG_LIMIT + i;
            g = CreateGadget(SLIDER_KIND, g, &ng, GTSL_Min, i == AL_RAIN ? 10 : 50, GTSL_Max, i == AL_RAIN ? 100 : 99,
                             GTSL_Level, al[i].limit, GTSL_LevelFormat, (ULONG)"%4ld", GTSL_MaxLevelLen, 4,
                             GTSL_LevelPlace, PLACETEXT_RIGHT, GA_RelVerify, TRUE, TAG_DONE);
        }
        ng.ng_TopEdge += bh + 4;
    }
    ng.ng_TopEdge += 8;
    ng.ng_Width = bw;
    ng.ng_Flags = PLACETEXT_IN;
    ng.ng_LeftEdge = x0;
    ng.ng_GadgetText = (UBYTE *)"Save";
    ng.ng_GadgetID = AG_SAVE;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    ng.ng_LeftEdge = x0 + (iw - bw) / 2;
    ng.ng_GadgetText = (UBYTE *)"Test";
    ng.ng_GadgetID = AG_TEST;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    ng.ng_LeftEdge = x0 + iw - bw;
    ng.ng_GadgetText = (UBYTE *)"Cancel";
    ng.ng_GadgetID = AG_CANCEL;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    wh = ng.ng_TopEdge + bh + 6 + scr->WBorBottom;
    wt = scr->BarHeight + 40;
    if (wt + wh > scr->Height)
        wt = scr->Height - wh;
    if (g)
        alwin = OpenWindowTags(NULL,
            WA_PubScreen, (ULONG)scr,
            WA_Left, (scr->Width - iw - 16) / 2 > 0 ? (scr->Width - iw - 16) / 2 : 0,
            WA_Top, wt > 0 ? wt : 0,
            WA_Width, iw + 16 + scr->WBorLeft + scr->WBorRight,
            WA_Height, wh,
            WA_Title, (ULONG)"ZorroMeter Alerts",
            WA_Gadgets, (ULONG)alglist,
            WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_Activate, TRUE,
            WA_SimpleRefresh, TRUE, WA_NewLookMenus, TRUE,
            WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | BUTTONIDCMP | SLIDERIDCMP |
                      CHECKBOXIDCMP | IDCMP_VANILLAKEY,
            TAG_DONE);
    if (!alwin) {
        FreeGadgets(alglist);
        alglist = NULL;
        return;
    }
    GT_RefreshWindow(alwin, NULL);
}

/* the alert settings changed: start afresh, so that a new limit speaks */
static void alerts_changed(void)
{
    memset(&rchip, 0, sizeof(rchip));
    memset(&rfast, 0, sizeof(rfast));
    memset(rdisk, 0, sizeof(rdisk));
    rainday[0] = 0;
    if (al[AL_RAIN].on && cfg.place[0] && (!wx.ok || strcmp(wx.forplace, cfg.place)))
        weather_fetch();
    else
        check_rain();
}

/* FALSE: the window is to close */
static BOOL alerts_msg(struct IntuiMessage *m)
{
    int id;
    switch (m->Class) {
    case IDCMP_VANILLAKEY:
        if (m->Code != 27)
            break;
        /* fall through */
    case IDCMP_CLOSEWINDOW:
        memcpy(al, alback, sizeof(al));
        return FALSE;
    case IDCMP_MOUSEMOVE:
    case IDCMP_GADGETUP:
        id = ((struct Gadget *)m->IAddress)->GadgetID;
        if (id >= AG_ON && id < AG_ON + NAL)
            al[id - AG_ON].on = (((struct Gadget *)m->IAddress)->Flags & GFLG_SELECTED) != 0;
        else if (id >= AG_LIMIT && id < AG_LIMIT + NAL)
            al[id - AG_LIMIT].limit = m->Code;
        else if (id == AG_TEST)
            say("ZorroMeter", "Alerts look like this");
        else if (id == AG_SAVE) {
            save_pos();
            alerts_changed();
            return FALSE;
        } else if (id == AG_CANCEL) {
            memcpy(al, alback, sizeof(al));
            return FALSE;
        }
        break;
    }
    return TRUE;
}

/* the meters follow the settings */
static void s_apply(void)
{
    if (anyshow(IT_CPU) && !cpureq)
        cpu_start();
    else if (!anyshow(IT_CPU) && cpureq)
        cpu_stop();
    if (need(IT_DISKS) && !nvols)
        read_disks();
    if (anyshow(IT_NET) && !nifs && !netmsg[0])
        read_net(0, TRUE);
    if (anyshow(IT_MUSIC))
        music_ask();
    if (need(IT_WEATHER) && cfg.place[0] &&
        (strcmp(wx.forplace, cfg.place) || wx.fahrenheit != cfg.fahrenheit || (!wx.ok && !wproc)))
        weather_fetch();
    fit();
    draw();
}

static void close_settings(void)
{
    if (!swin)
        return;
    CloseWindow(swin);
    swin = NULL;
    sW = NULL;
    FreeGadgets(sglist);
    sglist = NULL;
}

static void open_settings(void)
{
    struct NewGadget ng;
    struct Gadget *g;
    struct RastPort rp;
    WORD bh = fh + 6, lw, bw, lvw, x0, y, iw, wh, lh, wt;

    if (swin) {
        if (sW == W) {
            WindowToFront(swin);
            ActivateWindow(swin);
            return;
        }
        close_settings();       /* it was for another widget */
    }
    if (!vi && !(vi = visual_info(scr)))
        return;
    sW = W;
    sback = *W;
    strcpy(sbplace, cfg.place);
    sbfahr = cfg.fahrenheit;
    ssel = -1;

    InitRastPort(&rp);
    SetFont(&rp, font);
    lw = TextLength(&rp, (STRPTR)"Weather place", 13) + 12;
    bw = TextLength(&rp, (STRPTR)"Show/Hide", 9) + 20;
    lvw = TextLength(&rp, (STRPTR)"[  ] Fast memory (Gauges)", 25) + 30;
    iw = lvw + 8 + bw;
    if (lw + 160 > iw)
        iw = lw + 160;
    x0 = scr->WBorLeft + 8;

    s_labels();
    g = CreateContext(&sglist);
    memset(&ng, 0, sizeof(ng));
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = scr->Font;
    y = scr->WBorTop + scr->Font->ta_YSize + 1 + 8 + fh + 4;

    ng.ng_LeftEdge = x0;
    ng.ng_TopEdge = y;
    ng.ng_Width = lvw;
    /* on a low screen (640x256) the list shows fewer lines and scrolls */
    lh = NIT * fh + 12;
    wh = y + lh + 10 + 8 * (bh + 4) + 14 + scr->WBorBottom;
    if (wh > scr->Height)
        lh -= wh - scr->Height;
    if (lh < 3 * (bh + 4))
        lh = 3 * (bh + 4);
    ng.ng_Height = lh;
    ng.ng_GadgetText = (UBYTE *)"Meters, top to bottom";
    ng.ng_Flags = PLACETEXT_ABOVE;
    ng.ng_GadgetID = SG_LIST;
    g = g_list = CreateGadget(LISTVIEW_KIND, g, &ng, GTLV_Labels, (ULONG)&slist, GTLV_ShowSelected, 0,
                              GTLV_Selected, ssel, TAG_DONE);
    ng.ng_LeftEdge = x0 + lvw + 8;
    ng.ng_Width = bw;
    ng.ng_Height = bh;
    ng.ng_Flags = PLACETEXT_IN;
    ng.ng_GadgetText = (UBYTE *)"Up";
    ng.ng_GadgetID = SG_UP;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    ng.ng_TopEdge += bh + 4;
    ng.ng_GadgetText = (UBYTE *)"Down";
    ng.ng_GadgetID = SG_DOWN;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    ng.ng_TopEdge += bh + 4;
    ng.ng_GadgetText = (UBYTE *)"Show/Hide";
    ng.ng_GadgetID = SG_SHOW;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);

    y += lh + 10;
    ng.ng_LeftEdge = x0 + lw;
    ng.ng_Width = iw - lw;
    ng.ng_Flags = PLACETEXT_LEFT;
    ng.ng_TopEdge = y;
    ng.ng_GadgetText = (UBYTE *)"Look";
    ng.ng_GadgetID = SG_LOOK;
    g = g_look = CreateGadget(CYCLE_KIND, g, &ng, GTCY_Labels, (ULONG)lk_meter, GTCY_Active, 0,
                              GA_Disabled, TRUE, TAG_DONE);
    ng.ng_TopEdge += bh + 4;
    ng.ng_Width = iw - lw - TextLength(&rp, (STRPTR)" 240", 4) - 4;
    ng.ng_GadgetText = (UBYTE *)"Width";
    ng.ng_GadgetID = SG_WIDTH;
    g = CreateGadget(SLIDER_KIND, g, &ng, GTSL_Min, 70, GTSL_Max, 240, GTSL_Level, W->width,
                     GTSL_LevelFormat, (ULONG)"%4ld", GTSL_MaxLevelLen, 4,
                     GTSL_LevelPlace, PLACETEXT_RIGHT, GA_RelVerify, TRUE, TAG_DONE);
    ng.ng_TopEdge += bh + 4;
    ng.ng_Width = bh;
    ng.ng_GadgetText = (UBYTE *)"Auto-Hide";
    ng.ng_GadgetID = SG_AUTOHIDE;
    g = g_ah = CreateGadget(CHECKBOX_KIND, g, &ng, GTCB_Checked, W->autohide, GTCB_Scaled, TRUE, TAG_DONE);
    ng.ng_TopEdge += bh + 4;
    ng.ng_Width = iw - lw;
    ng.ng_GadgetText = (UBYTE *)"Theme";
    ng.ng_GadgetID = SG_THEME;
    g = CreateGadget(CYCLE_KIND, g, &ng, GTCY_Labels, (ULONG)themename, GTCY_Active, W->theme, TAG_DONE);
    ng.ng_TopEdge += bh + 4;
    ng.ng_Width = bh;
    ng.ng_GadgetText = (UBYTE *)"Round corners";
    ng.ng_GadgetID = SG_ROUND;
    g = CreateGadget(CHECKBOX_KIND, g, &ng, GTCB_Checked, W->round, GTCB_Scaled, TRUE, TAG_DONE);
    ng.ng_TopEdge += bh + 4;
    ng.ng_Width = iw - lw;
    ng.ng_GadgetText = (UBYTE *)"Weather place";
    ng.ng_GadgetID = SG_PLACE;
    g = g_place = CreateGadget(STRING_KIND, g, &ng, GTST_String, (ULONG)cfg.place, GTST_MaxChars, 47, TAG_DONE);
    ng.ng_TopEdge += bh + 4;
    ng.ng_Width = bh;
    ng.ng_GadgetText = (UBYTE *)"Fahrenheit";
    ng.ng_GadgetID = SG_FAHR;
    g = CreateGadget(CHECKBOX_KIND, g, &ng, GTCB_Checked, cfg.fahrenheit, GTCB_Scaled, TRUE, TAG_DONE);

    ng.ng_TopEdge += bh + 12;
    ng.ng_LeftEdge = x0;
    ng.ng_Width = bw;
    ng.ng_Flags = PLACETEXT_IN;
    ng.ng_GadgetText = (UBYTE *)"Save";
    ng.ng_GadgetID = SG_SAVE;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    ng.ng_LeftEdge = x0 + iw - bw;
    ng.ng_GadgetText = (UBYTE *)"Cancel";
    ng.ng_GadgetID = SG_CANCEL;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    wh = ng.ng_TopEdge + bh + 6 + scr->WBorBottom;
    if (!g) {
        FreeGadgets(sglist);
        sglist = NULL;
        sW = NULL;
        return;
    }
    wt = scr->BarHeight + 20;
    if (wt + wh > scr->Height)
        wt = scr->Height > wh ? scr->Height - wh : 0;
    if (nwg > 1)
        snprintf(stitle, sizeof(stitle), "ZorroMeter Settings: widget %ld", (long)(W - wgs) + 1);
    else
        strcpy(stitle, "ZorroMeter Settings");
    swin = OpenWindowTags(NULL,
        WA_PubScreen, (ULONG)scr,
        WA_Left, (scr->Width - iw - 16) / 2 > 0 ? (scr->Width - iw - 16) / 2 : 0,
        WA_Top, wt,
        WA_Width, iw + 16 + scr->WBorLeft + scr->WBorRight,
        WA_Height, wh,
        WA_Title, (ULONG)stitle,
        WA_Gadgets, (ULONG)sglist,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_Activate, TRUE,
        WA_SimpleRefresh, TRUE, WA_NewLookMenus, TRUE,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | LISTVIEWIDCMP | BUTTONIDCMP | CYCLEIDCMP |
                  SLIDERIDCMP | STRINGIDCMP | CHECKBOXIDCMP | IDCMP_VANILLAKEY,
        TAG_DONE);
    if (!swin) {
        FreeGadgets(sglist);
        sglist = NULL;
        sW = NULL;
        return;
    }
    GT_RefreshWindow(swin, NULL);
}

static void s_cancel(void)
{
    struct Window *w = W->w_win;
    BOOL c = W->w_collapsed;
    int width = W->width;
    WORD x = W->w_x, y = W->w_y;
    BOOL wasround = W->round;
    *W = sback;
    if (W->round && !wasround)
        W->reshape = 2;
    W->w_win = w;
    W->w_collapsed = c;
    W->w_x = x;
    W->w_y = y;
    W->width = width;
    strcpy(cfg.place, sbplace);
    cfg.fahrenheit = sbfahr;
    if (width != sback.width)
        set_width(sback.width);
    sync_menu();
    s_apply();
}

/* FALSE: the window is to close; W is the widget of the window */
static BOOL settings_msg(struct IntuiMessage *m)
{
    struct Gadget *g = (struct Gadget *)m->IAddress;
    UWORD code = m->Code;
    BOOL keep = TRUE;
    UBYTE t;
    int it;

    switch (m->Class) {
    case IDCMP_CLOSEWINDOW:
        s_cancel();
        return FALSE;
    case IDCMP_VANILLAKEY:
        if (code == 27) {
            s_cancel();
            return FALSE;
        }
        break;
    case IDCMP_MOUSEMOVE:
    case IDCMP_GADGETUP:
        switch (g->GadgetID) {
        case SG_LIST:
            ssel = code;
            s_look();
            break;
        case SG_UP:
            if (ssel > 0) {
                t = order[ssel]; order[ssel] = order[ssel - 1]; order[ssel - 1] = t;
                ssel--;
                s_labels();
                s_apply();
            }
            break;
        case SG_DOWN:
            if (ssel >= 0 && ssel < NIT - 1) {
                t = order[ssel]; order[ssel] = order[ssel + 1]; order[ssel + 1] = t;
                ssel++;
                s_labels();
                s_apply();
            }
            break;
        case SG_SHOW:
            if (ssel >= 0) {
                shown[order[ssel]] = !shown[order[ssel]];
                s_labels();
                s_apply();
            }
            break;
        case SG_LOOK:
            if (ssel >= 0) {
                it = order[ssel];
                W->style[it] = code;
                s_labels();
                s_apply();
            }
            break;
        case SG_WIDTH:
            set_width(code);
            break;
        case SG_THEME:
            W->theme = code;
            draw();
            break;
        case SG_ROUND:
            W->round = (g->Flags & GFLG_SELECTED) != 0;
            if (W->round)
                W->reshape = 2;
            draw();
            break;
        case SG_PLACE:
            strncpy(cfg.place, (char *)((struct StringInfo *)g->SpecialInfo)->Buffer, sizeof(cfg.place) - 1);
            if (cfg.place[0] && !anyshow(IT_WEATHER))
                shown[IT_WEATHER] = TRUE;
            s_labels();
            s_apply();
            break;
        case SG_FAHR:
            cfg.fahrenheit = (g->Flags & GFLG_SELECTED) != 0;
            s_apply();
            break;
        case SG_AUTOHIDE:
            W->autohide = (g->Flags & GFLG_SELECTED) != 0;
            sync_menu();
            if (widget && win) {
                if (W->autohide && win->LeftEdge + win->Width != scr->Width)
                    MoveWindow(win, scr->Width - win->Width - win->LeftEdge, 0);
                else if (!W->autohide && collapsed)
                    slide(TRUE);
            }
            break;
        case SG_SAVE:
            /* a place typed without Return counts too */
            strncpy(cfg.place, (char *)((struct StringInfo *)g_place->SpecialInfo)->Buffer,
                    sizeof(cfg.place) - 1);
            s_apply();
            save_pos();
            keep = FALSE;
            break;
        case SG_CANCEL:
            s_cancel();
            keep = FALSE;
            break;
        }
        break;
    }
    return keep;
}

/* ------------------------------------------------------------------ */
/* settings                                                            */

static void apply_tt(const char *k, const char *v)
{
    if (!Stricmp((STRPTR)k, (STRPTR)"CPU")) shown[IT_CPU] = Stricmp((STRPTR)v, (STRPTR)"NO") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"NET")) shown[IT_NET] = Stricmp((STRPTR)v, (STRPTR)"NO") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"DISKS")) shown[IT_DISKS] = Stricmp((STRPTR)v, (STRPTR)"NO") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"WIDTH")) { int w = atoi(v); if (w >= 60 && w <= 600) W->width = w; }
    else if (!Stricmp((STRPTR)k, (STRPTR)"STYLE"))
        set_all_styles(!Stricmp((STRPTR)v, (STRPTR)"GAUGES") ? STYLE_GAUGES :
                       !Stricmp((STRPTR)v, (STRPTR)"GRAPHS") ? STYLE_GRAPHS :
                       !Stricmp((STRPTR)v, (STRPTR)"RINGS") ? STYLE_RINGS : STYLE_BARS);
    else if (!Stricmp((STRPTR)k, (STRPTR)"AUTOHIDE")) W->autohide = Stricmp((STRPTR)v, (STRPTR)"NO") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"ORDER")) parse_order(v);
    else if (!Stricmp((STRPTR)k, (STRPTR)"CLOCK"))
        W->style[IT_CLOCK] = !Stricmp((STRPTR)v, (STRPTR)"ANALOG") ? 1 : !Stricmp((STRPTR)v, (STRPTR)"BIG") ? 2 : 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"CORNERS")) W->round = Stricmp((STRPTR)v, (STRPTR)"SQUARE") != 0;
    else if (!Stricmp((STRPTR)k, (STRPTR)"THEME")) {
        int t;
        for (t = 0; t < NTHEME; t++)
            if (!Stricmp((STRPTR)v, (STRPTR)themename[t]))
                W->theme = t;
    }
    else if (!Stricmp((STRPTR)k, (STRPTR)"ALERTS")) {
        if (!Stricmp((STRPTR)v, (STRPTR)"NO"))
            al[AL_MEM].on = al[AL_DISK].on = al[AL_NET].on = al[AL_RAIN].on = FALSE;
    }
    else if (!Stricmp((STRPTR)k, (STRPTR)"FORECAST"))
        W->style[IT_WEATHER] = !Stricmp((STRPTR)v, (STRPTR)"NO");
    else if (!Stricmp((STRPTR)k, (STRPTR)"TEMP")) cfg.fahrenheit = !Stricmp((STRPTR)v, (STRPTR)"F");
    else if (!Stricmp((STRPTR)k, (STRPTR)"WEATHER")) {
        strncpy(cfg.place, v, sizeof(cfg.place) - 1);
        shown[IT_WEATHER] = cfg.place[0] != 0;
    }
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
    static LONG a[19];
    struct RDArgs *rd = ReadArgs((STRPTR)"CPU/K,NET/K,DISKS/K,WIDTH/K,MODE/K,NETUP/K,NETDOWN/K,LEFT/K,TOP/K,"
                                 "STYLE/K,AUTOHIDE/K,ORDER/K,CLOCK/K,WEATHER/K,TEMP/K,THEME/K,CORNERS/K,FORECAST/K,ALERTS/K", a, NULL);
    static const char *k[] = { "CPU", "NET", "DISKS", "WIDTH", "MODE", "NETUP", "NETDOWN", "LEFT", "TOP",
                               "STYLE", "AUTOHIDE", "ORDER", "CLOCK", "WEATHER", "TEMP", "THEME", "CORNERS", "FORECAST", "ALERTS" };
    int i;
    if (!rd)
        return;
    for (i = 0; i < 19; i++)
        if (a[i])
            apply_tt(k[i], (char *)a[i]);
    FreeArgs(rd);
}

/* the settings, kept in ENVARC:ZorroMeter.prefs:
 * "5 fahrenheit widgets memory limit disk limit net rain limit |place|x y width autohide ORDER STYLES theme round;..."
 * (STYLES: a digit for each meter, in KWCHFDNSM order); what is set from
 * ZorroMeter itself wins over the tool types */
static void load_pos(void)
{
    char buf[640];
    long v;
    if (GetVar((STRPTR)"ZorroMeter.prefs", (STRPTR)buf, sizeof(buf), GVF_GLOBAL_ONLY) <= 0 ||
        sscanf(buf, "%ld", &v) != 1)
        return;
    W = &wgs[0];
    if (v == 4 || v == 5) {
        long fa, n;
        char *p1 = strchr(buf, '|'), *p2 = p1 ? strchr(p1 + 1, '|') : NULL, *p;
        int l;
        if (sscanf(buf, "%ld %ld %ld", &v, &fa, &n) != 3 || !p2)
            return;
        cfg.fahrenheit = fa != 0;
        {
            long mo, ml, d, dl, no, ro, rl;     /* since 0.7 */
            if (sscanf(buf, "%*d %*d %*d %ld %ld %ld %ld %ld %ld %ld", &mo, &ml, &d, &dl, &no, &ro, &rl) == 7) {
                al[AL_MEM].on = mo != 0;
                al[AL_DISK].on = d != 0;
                al[AL_NET].on = no != 0;
                al[AL_RAIN].on = ro != 0;
                if (ml >= 50 && ml <= 99) al[AL_MEM].limit = ml;
                if (dl >= 50 && dl <= 99) al[AL_DISK].limit = dl;
                if (rl >= 10 && rl <= 100) al[AL_RAIN].limit = rl;
            }
        }
        l = p2 - p1 - 1 < (int)sizeof(cfg.place) - 1 ? p2 - p1 - 1 : (int)sizeof(cfg.place) - 1;
        memcpy(cfg.place, p1 + 1, l);
        cfg.place[l] = 0;
        nwg = 0;
        for (p = p2 + 1; p && *p && nwg < MAXWG; ) {
            long x, y, w, ah, th = 0, rd = 1;
            char o[16], st[16];
            int k;
            if (sscanf(p, "%ld %ld %ld %ld %15s %15s %ld %ld", &x, &y, &w, &ah, o, st, &th, &rd) < 6)
                break;
            W = &wgs[nwg];
            init_widget(W);
            savex = x;
            savey = y;
            if (w >= 70 && w <= 240)
                W->width = w;
            W->autohide = ah != 0;
            W->theme = th >= 0 && th < NTHEME ? th : 0;
            W->round = rd != 0;
            parse_order(o);
            for (k = 0; k < NIT && st[k]; k++)
                if (st[k] >= '0' && st[k] <= (k == IT_WEATHER || k == IT_SYSTEM || k == IT_MUSIC ? '1' : k == IT_CLOCK ? '2' : '3'))
                    W->style[k] = st[k] - '0';
            nwg++;
            if ((p = strchr(p, ';')))
                p++;
        }
        if (!nwg) {
            init_widget(&wgs[0]);
            nwg = 1;
        }
    } else if (v == 2 || v == 3) {
        long x, y, st, ah, w, ck, fa;
        char o[16];
        int n = sscanf(buf, "%ld %ld %ld %ld %ld %ld %ld %ld %15s", &v, &x, &y, &st, &ah, &w, &ck, &fa, o);
        if (n < 5)
            return;
        savex = x;
        savey = y;
        if (st >= STYLE_BARS && st <= STYLE_GRAPHS)
            set_all_styles(st);
        W->autohide = ah != 0;
        if (v == 3 && n == 9) {
            char *p = strchr(buf, '|');
            if (w >= 70 && w <= 240)
                W->width = w;
            W->style[IT_CLOCK] = ck == 1;
            cfg.fahrenheit = fa != 0;
            parse_order(o);
            if (p) {
                strncpy(cfg.place, p + 1, sizeof(cfg.place) - 1);
                cfg.place[sizeof(cfg.place) - 1] = 0;
                if ((p = strchr(cfg.place, '\n')))
                    *p = 0;
            }
        }
    }
    W = &wgs[0];
}

static void save_pos(void)
{
    char buf[640], o[NIT + 1], st[NIT + 1];
    struct Widget *sv = W;
    int i, k, n;
    if (!scr)
        return;
    for (i = 0; cfg.place[i]; i++)      /* the mark between the fields */
        if (cfg.place[i] == '|' || cfg.place[i] == '\n')
            cfg.place[i] = ' ';
    n = snprintf(buf, sizeof(buf), "5 %ld %ld %ld %ld %ld %ld %ld %ld %ld |%s|", (long)cfg.fahrenheit,
                 (long)nwg, (long)al[AL_MEM].on, (long)al[AL_MEM].limit, (long)al[AL_DISK].on,
                 (long)al[AL_DISK].limit, (long)al[AL_NET].on, (long)al[AL_RAIN].on, (long)al[AL_RAIN].limit,
                 cfg.place);
    for (i = 0; i < nwg && n < (int)sizeof(buf) - 60; i++) {
        long x, y;
        W = &wgs[i];
        order_string(o);
        for (k = 0; k < NIT; k++)
            st[k] = '0' + W->style[k];
        st[NIT] = 0;
        x = win ? (collapsed ? scr->Width - W->width : win->LeftEdge) : savex;
        y = win ? win->TopEdge : savey;
        n += snprintf(buf + n, sizeof(buf) - n, "%s%ld %ld %ld %ld %s %s %ld %ld", i ? ";" : "", x, y,
                      (long)W->width, (long)W->autohide, o, st, (long)W->theme, (long)W->round);
    }
    W = sv;
    SetVar((STRPTR)"ZorroMeter.prefs", (STRPTR)buf, -1, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
}

/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    struct MsgPort *tport;
    struct timerequest *treq;
    struct timeval last, now;
    BOOL run = TRUE;
    ULONG ticks = 0, acc = 0;
    int i;

    TR("main");
    maintask = FindTask(NULL);
    if (FindPort((STRPTR)"ZorroMeter")) {
        /* already running: nothing to do */
        return 0;
    }
    init_widget(&wgs[0]);
    nwg = 1;
    W = &wgs[0];
    if (argc == 0)
        read_tooltypes((struct WBStartup *)argv);
    else
        read_args();
    load_pos();
    W = &wgs[0];

    TR("args");
    if (!(scr = LockPubScreen(NULL)))
        return 20;
    dri = GetScreenDrawInfo(scr);
    if (!(font = OpenFont(scr->Font)))
        font = GfxBase->DefaultFont, ownfont = FALSE;
    fh = font->tf_YSize;
    fb = font->tf_Baseline;
    InitRastPort(&mrp);
    SetFont(&mrp, font);
    get_pens();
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
        if (anyshow(IT_CPU))
            cpu_start();
        wsig = AllocSignal(-1);
        if (anyshow(IT_DISKS))
            read_disks();
        if (anyshow(IT_NET))
            read_net(0, TRUE);

        /* at startup the Zorro desktop may still be coming: wait for it
         * a little, so that we do not end up behind it */
        if (cfg.mode == 0 && !zorro_desktop() && FindPort((STRPTR)"ZORRO")) {
            for (i = 0; i < 20 && !zorro_desktop(); i++)
                Delay(25);
        }
        TR("before open");
        if (!open_all())
            run = FALSE;
        TR("opened");

        GetSysTime(&last);
        treq->tr_node.io_Command = TR_ADDREQUEST;
        treq->tr_time.tv_secs = 0;
        treq->tr_time.tv_micro = TICK_US;
        SendIO((struct IORequest *)treq);

        while (run) {
            ULONG mask = (1UL << tport->mp_SigBit) | (swin ? 1UL << swin->UserPort->mp_SigBit : 0) |
                         (wsig >= 0 ? 1UL << wsig : 0) | SIGBREAKF_CTRL_C, sig;
            BOOL changed = FALSE;
            for (i = 0; i < nwg; i++)
                if (wgs[i].w_win)
                    mask |= 1UL << wgs[i].w_win->UserPort->mp_SigBit;
            if (awin)
                mask |= 1UL << awin->UserPort->mp_SigBit;
            if (mport)
                mask |= 1UL << mport->mp_SigBit;
            if (alwin)
                mask |= 1UL << alwin->UserPort->mp_SigBit;
            sig = Wait(mask);
            if (sig & SIGBREAKF_CTRL_C)
                break;
            if (awin && (sig & (1UL << awin->UserPort->mp_SigBit))) {
                struct IntuiMessage *m;
                BOOL click = FALSE;
                while ((m = (struct IntuiMessage *)GetMsg(awin->UserPort))) {
                    if (m->Class == IDCMP_MOUSEBUTTONS && m->Code == SELECTUP)
                        click = TRUE;
                    ReplyMsg((struct Message *)m);
                }
                if (click) {
                    nmsg = 0;
                    close_msgs();
                }
            }
            while (alwin) {
                struct IntuiMessage *m = GT_GetIMsg(alwin->UserPort), cp;
                if (!m)
                    break;
                cp = *m;
                if (cp.Class == IDCMP_REFRESHWINDOW) {
                    GT_BeginRefresh(alwin);
                    GT_EndRefresh(alwin, TRUE);
                }
                GT_ReplyIMsg(m);
                if (cp.Class != IDCMP_REFRESHWINDOW && !alerts_msg(&cp))
                    close_alerts();
            }
            if (mport && (sig & (1UL << mport->mp_SigBit)) && music_answers()) {
                if (mcmds)
                    music_ask();
                for (i = 0; i < nwg; i++) {
                    W = &wgs[i];
                    if (shown[IT_MUSIC] && win) {
                        fit();
                        if (!collapsed)
                            draw();
                    }
                }
            }
            if (wsig >= 0 && (sig & (1UL << wsig))) {
                weather_done();
                check_rain();
                /* another place or unit was picked while this one came */
                if (cfg.place[0] && (strcmp(wplace, cfg.place) || wfahr != cfg.fahrenheit))
                    weather_fetch();
                for (i = 0; i < nwg; i++) {
                    W = &wgs[i];
                    fit();
                    if (!collapsed)
                        draw();
                }
            }
            if (swin) {
                struct IntuiMessage *m;
                W = sW;
                while (swin && (m = GT_GetIMsg(swin->UserPort))) {
                    struct IntuiMessage cp = *m;
                    if (cp.Class == IDCMP_REFRESHWINDOW) {
                        GT_BeginRefresh(swin);
                        GT_EndRefresh(swin, TRUE);
                        GT_ReplyIMsg(m);
                        continue;
                    }
                    GT_ReplyIMsg(m);
                    W = sW;
                    if (!settings_msg(&cp))
                        close_settings();
                }
            }
            if (sig & (1UL << tport->mp_SigBit)) {
                ULONG dt;
                WaitIO((struct IORequest *)treq);
                GetSysTime(&now);
                /* the clock may have been set: then a tick is what it should be */
                if (now.tv_secs < last.tv_secs || now.tv_secs - last.tv_secs > 60)
                    acc += TICK_US;
                else
                    acc += (now.tv_secs - last.tv_secs) * 1000000 + now.tv_micro - last.tv_micro;
                last = now;
                if (acc >= 1000000 - TICK_US / 2) {
                    BOOL busy = FALSE;
                    /* once a second: the meters */
                    dt = acc;
                    acc = 0;
                    ticks++;
                    upsecs += (dt + 500000) / 1000000;
                    age_msgs();
                    if (al[AL_MEM].on) {
                        check_mem(&rchip, MEMF_CHIP, "Chip");
                        check_mem(&rfast, MEMF_FAST, "Fast");
                    }
                    if (cpureq)
                        cpu_sample();
                    if (need(IT_WEATHER) && cfg.place[0] && !wproc &&
                        (ticks == 1 || ticks % 1200 == 0 || (!wx.ok && ticks % 120 == 0)))
                        weather_fetch();
                    {
                        ULONG cf = AvailMem(MEMF_CHIP), ct = AvailMem(MEMF_CHIP | MEMF_TOTAL);
                        ULONG ff = AvailMem(MEMF_FAST), ft = AvailMem(MEMF_FAST | MEMF_TOTAL);
                        if (ct) hpush(&hchip, (ULONG)((double)(ct - cf) * 100 / ct));
                        if (ft) hpush(&hfast, (ULONG)((double)(ft - ff) * 100 / ft));
                    }
                    if (anyshow(IT_MUSIC))
                        music_ask();
                    if (need(IT_DISKS) && ticks % 10 == 0) {
                        read_disks();
                        if (al[AL_DISK].on)
                            check_disks();
                    }
                    if (anyshow(IT_NET) || al[AL_NET].on) {
                        read_net(dt, ticks % 5 == 0);
                        check_net();
                    }
                    for (i = 0; i < nwg; i++) {
                        /* the button went up over another window */
                        if (wgs[i].dragging && IntuitionBase->ActiveWindow != wgs[i].w_win)
                            wgs[i].dragging = FALSE;
                        if (wgs[i].dragging)
                            busy = TRUE;
                    }
                    /* the Zorro desktop came or went: widgets or windows */
                    if (cfg.mode == 0 && !busy && (zorro_desktop() != NULL) != widget) {
                        close_all();
                        if (!open_all()) {
                            run = FALSE;
                            break;
                        }
                        for (i = 0; i < nwg; i++)
                            wgs[i].reshape = 5;     /* when the desktop has drawn itself */
                    }
                    for (i = 0; i < nwg; i++) {
                        W = &wgs[i];
                        if (!win && !open_win())    /* memory was short before */
                            continue;
                        if (widget && hidden_by_desktop())
                            WindowToFront(win);
                        fit();
                        if (!collapsed)
                            draw();
                    }
                }
                for (i = 0; i < nwg; i++) {
                    W = &wgs[i];
                    if (win && widget && W->autohide && !W->dragging)
                        hover();
                    /* round corners: closed for a moment, so that what is under
                     * them is drawn, and opened again over it */
                    if (win && W->reshape > 0 && !W->dragging && --W->reshape == 0 && widget) {
                        BOOL act = IntuitionBase->ActiveWindow == win;
                        close_win();
                        Delay(12);
                        if (open_win() && act)
                            ActivateWindow(win);    /* its menu stays at hand */
                    }
                }
                treq->tr_node.io_Command = TR_ADDREQUEST;
                treq->tr_time.tv_secs = 0;
                treq->tr_time.tv_micro = TICK_US;
                SendIO((struct IORequest *)treq);
            }
            for (i = 0; i < nwg && run && !changed; i++) {
                struct IntuiMessage *m;
                W = &wgs[i];
                while (!changed && win && (m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
                    ULONG cl = m->Class;
                    UWORD code = m->Code;
                    WORD mx = m->MouseX, my = m->MouseY;
                    ULONG secs = m->Seconds, micros = m->Micros;
                    ReplyMsg((struct Message *)m);
                    switch (cl) {
                    case IDCMP_CLOSEWINDOW:
                        run = FALSE;
                        break;
                    case IDCMP_VANILLAKEY:
                        if (code == 27 || code == 'q')
                            run = FALSE;
                        break;
                    case IDCMP_ACTIVEWINDOW:
                        sync_menu();        /* the menu shows this widget's Auto-Hide */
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
                    {
                        BOOL dbl = FALSE;
                        if (code == SELECTDOWN) {
                            dbl = DoubleClick(W->clsecs, W->clmicros, secs, micros);
                            W->clsecs = dbl ? 0 : secs;     /* a third click is a new first */
                            W->clmicros = dbl ? 0 : micros;
                        }
                        if (code == SELECTDOWN && music_click(mx, my))
                            ;
                        else if (dbl && !collapsed && my >= W->nety0 && my < W->nety1)
                            open_zorronet();
                        else if (widget && code == SELECTDOWN) {
                            W->dragging = TRUE;
                            W->mx0 = win->LeftEdge;
                            W->my0 = win->TopEdge;
                            W->dx = mx;
                            W->dy = my;
                        } else if (code == SELECTUP && W->dragging) {
                            W->dragging = FALSE;
                            /* near the right edge: docked again */
                            if (win->LeftEdge + win->Width > scr->Width - 16 &&
                                win->LeftEdge + win->Width != scr->Width)
                                MoveWindow(win, scr->Width - win->Width - win->LeftEdge, 0);
                            if (W->round && !W->autohide && (W->mx0 != win->LeftEdge || W->my0 != win->TopEdge))
                                W->reshape = 2;
                            save_pos();
                        } else if (!widget && code == SELECTUP)
                            save_pos();
                    }
                        break;
                    case IDCMP_MOUSEMOVE:
                        if (W->dragging) {
                            WORD nx = win->LeftEdge + mx - W->dx, ny = win->TopEdge + my - W->dy;
                            if (W->autohide)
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
                        while (mc != MENUNULL && win && !changed) {
                            struct MenuItem *it = ItemAddress(menus, mc);
                            LONG id = it ? (LONG)ITEMNUM(mc) : -1;
                            UWORD sub = SUBNUM(mc);
                            mc = it ? it->NextSelect : MENUNULL;
                            if (id >= MI_BARS && id <= MI_RINGS) {
                                set_all_styles(id - MI_BARS);
                                if (swin && sW == W)
                                    s_labels();
                                fit();
                                draw();
                                save_pos();
                            } else if (id == MI_AUTOHIDE) {
                                W->autohide = (it->Flags & CHECKED) != 0;
                                if (widget) {
                                    if (W->autohide && win->LeftEdge + win->Width != scr->Width)
                                        MoveWindow(win, scr->Width - win->Width - win->LeftEdge, 0);
                                    else if (!W->autohide && collapsed)
                                        slide(TRUE);
                                }
                                save_pos();
                            } else if (id == MI_SETTINGS)
                                open_settings();
                            else if (id == MI_ALERTS)
                                open_alerts();
                            else if (id == MI_NEWW) {
                                new_widget(sub == NOSUB || sub == 0 ? -1 : (int)sub - 1);
                                changed = TRUE;
                            } else if (id == MI_REMW) {
                                if (remove_widget())
                                    changed = TRUE;
                            } else if (id == MI_ONLINE) net_command(TRUE);
                            else if (id == MI_OFFLINE) {
                                netquiet = upsecs + 60;     /* no alert for this */
                                net_command(FALSE);
                            }
                            else if (id == MI_ABOUT) about();
                            else if (id == MI_QUIT) run = FALSE;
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
        close_settings();
        close_alerts();
        close_msgs();
        save_pos();
        close_all();
        music_stop();
        cpu_stop();
        weather_stop();
        if (wsig >= 0)
            FreeSignal(wsig);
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
    if (vi) FreeVisualInfo(vi);
    free_pens();
    if (dri) FreeScreenDrawInfo(scr, dri);
    UnlockPubScreen(NULL, scr);
    return 0;
}
