/*
 * ZorroMeter - meters for the Workbench screen: clock, CPU, memory,
 * disks and network. Part of the Zorro package (AmigaOS 3.2+, 68020+).
 *
 * In a window of its own, or as a widget on the Zorro desktop: when the
 * Zorro desktop is open, ZorroMeter sits on it without borders (drag it
 * with the left button) and stays in front of it.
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
 * MODE=AUTO|WINDOW|WIDGET, NETUP="command", NETDOWN="command" (%i = the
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

#define VERSION "0.1"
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
} cfg = { TRUE, TRUE, TRUE, 210, 0,
          "C:ConfigureNetInterface %i ONLINE", "C:ConfigureNetInterface %i OFFLINE" };

#define MAXVOL  10
#define MAXIF   6
#define HIST    200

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
static UBYTE hist[HIST];
static int nhist;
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
};
static struct NetIf ifs[MAXIF];
static int nifs;
static BOOL roadshow;
static char netmsg[48];

/* ------------------------------------------------------------------ */
/* small helpers                                                       */

static void fmt_size(char *b, ULONG len, ULONG kb)
{
    if (kb >= 1024 * 1024)
        snprintf(b, len, "%ld.%ld GB", (long)(kb / (1024 * 1024)), (long)((kb % (1024 * 1024)) * 10 / (1024 * 1024)));
    else if (kb >= 1024)
        snprintf(b, len, "%ld.%ld MB", (long)(kb / 1024), (long)((kb % 1024) * 10 / 1024));
    else
        snprintf(b, len, "%ld KB", (long)kb);
}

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
    if (nhist < HIST)
        hist[nhist++] = load;
    else {
        memmove(hist, hist + 1, HIST - 1);
        hist[HIST - 1] = load;
    }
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
        struct NetIf old[MAXIF];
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

static WORD left(void)  { return widget ? PAD : win->BorderLeft + PAD; }
static WORD top(void)   { return widget ? PAD : win->BorderTop + 2; }
static WORD inner(void) { return (widget ? win->Width : win->Width - win->BorderLeft - win->BorderRight) - 2 * PAD; }

static int rows_height(void)
{
    int h = fh + 2;                             /* clock */
    if (cfg.cpu) h += fh + 2 + 22 + 4;          /* CPU + graph */
    h += 2 * (fh + 2) + 4;                      /* memory */
    if (cfg.disks) h += nvols * (fh + 2) + 4;
    if (cfg.net) h += (nifs ? nifs * 2 : 1) * (fh + 2) + 4;
    return h;
}

static void text(struct RastPort *rp, WORD x, WORD y, const char *s, UWORD pen)
{
    SetAPen(rp, pen);
    Move(rp, x, y + fb);
    Text(rp, (STRPTR)s, strlen(s));
}

static void text_right(struct RastPort *rp, WORD x2, WORD y, const char *s, UWORD pen)
{
    WORD w = TextLength(rp, (STRPTR)s, strlen(s));
    text(rp, x2 - w, y, s, pen);
}

/* a bar from x to x+w, filled by part/whole */
static void bar(struct RastPort *rp, WORD x, WORD y, WORD w, ULONG part, ULONG whole, BOOL warn)
{
    UWORD *pens = dri->dri_Pens;
    WORD h = fh - 2, f;
    if (w < 4) return;
    SetAPen(rp, pens[SHADOWPEN]);
    Move(rp, x, y + h); Draw(rp, x, y); Draw(rp, x + w, y);
    SetAPen(rp, pens[SHINEPEN]);
    Draw(rp, x + w, y + h); Draw(rp, x, y + h);
    f = whole ? (WORD)((double)part * (w - 2) / whole) : 0;
    if (f > w - 2) f = w - 2;
    SetAPen(rp, pens[BACKGROUNDPEN]);
    RectFill(rp, x + 1, y + 1, x + w - 1, y + h - 1);
    if (f > 0) {
        SetAPen(rp, warn ? pens[SHADOWPEN] : pens[FILLPEN]);
        RectFill(rp, x + 1, y + 1, x + f, y + h - 1);
    }
}

static void draw(void)
{
    struct RastPort *rp;
    UWORD *pens;
    WORD x, y, w, lw, vw;
    char a[48], b[48];
    int i;

    if (!win)
        return;
    rp = win->RPort;
    pens = dri->dri_Pens;
    SetFont(rp, font);
    SetDrMd(rp, JAM1);
    x = left(); y = top(); w = inner();
    lw = TextLength(rp, (STRPTR)"Chip ", 5);
    vw = TextLength(rp, (STRPTR)"999.9 MB", 8) + 4;

    SetAPen(rp, pens[BACKGROUNDPEN]);
    RectFill(rp, x - (widget ? PAD - 1 : PAD), y, x + w + (widget ? PAD - 1 : PAD - 1),
             (widget ? win->Height - 2 : win->Height - win->BorderBottom - 1));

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
        snprintf(a, sizeof(a), "%s %s", day, date);
        text(rp, x, y, a, pens[TEXTPEN]);
        text_right(rp, x + w, y, tm, pens[HIGHLIGHTTEXTPEN]);
        y += fh + 2;
    }
    /* CPU */
    if (cfg.cpu) {
        text(rp, x, y, "CPU", pens[TEXTPEN]);
        if (cpuload >= 0) {
            snprintf(a, sizeof(a), "%d%%", cpuload);
            bar(rp, x + lw, y + 1, w - lw - vw, cpuload, 100, FALSE);
            text_right(rp, x + w, y, a, pens[TEXTPEN]);
        }
        y += fh + 2;
        {
            WORD gh = 22, gx, i0, n;
            SetAPen(rp, pens[SHADOWPEN]);
            Move(rp, x, y + gh); Draw(rp, x, y); Draw(rp, x + w, y);
            SetAPen(rp, pens[SHINEPEN]);
            Draw(rp, x + w, y + gh); Draw(rp, x, y + gh);
            n = w - 2 < nhist ? w - 2 : nhist;
            i0 = nhist - n;
            SetAPen(rp, pens[FILLPEN]);
            for (gx = 0; gx < n; gx++) {
                WORD v = hist[i0 + gx] * (gh - 2) / 100;
                if (v > 0)
                    RectFill(rp, x + w - n + gx, y + gh - 1 - v, x + w - n + gx, y + gh - 1);
            }
            y += gh + 4;
        }
    }
    /* memory */
    {
        ULONG cf = AvailMem(MEMF_CHIP) / 1024, ct = AvailMem(MEMF_CHIP | MEMF_TOTAL) / 1024;
        ULONG ff = AvailMem(MEMF_FAST) / 1024, ft = AvailMem(MEMF_FAST | MEMF_TOTAL) / 1024;
        text(rp, x, y, "Chip", pens[TEXTPEN]);
        bar(rp, x + lw, y + 1, w - lw - vw, ct - cf, ct, cf < ct / 10);
        fmt_size(a, sizeof(a), cf);
        text_right(rp, x + w, y, a, pens[TEXTPEN]);
        y += fh + 2;
        text(rp, x, y, "Fast", pens[TEXTPEN]);
        if (ft) {
            bar(rp, x + lw, y + 1, w - lw - vw, ft - ff, ft, ff < ft / 10);
            fmt_size(a, sizeof(a), ff);
        } else
            strcpy(a, "none");
        text_right(rp, x + w, y, a, pens[TEXTPEN]);
        y += fh + 2 + 4;
    }
    /* disks: name, bar of the used part, free */
    if (cfg.disks) {
        WORD nw = TextLength(rp, (STRPTR)"WorkBench", 9) + 4;
        for (i = 0; i < nvols; i++) {
            struct Vol *v = &vols[i];
            char nm[32];
            int k = strlen(v->name);
            strcpy(nm, v->name);
            while (k > 1 && TextLength(rp, (STRPTR)nm, k) > nw - 4)
                nm[--k] = 0;
            text(rp, x, y, nm, pens[TEXTPEN]);
            bar(rp, x + nw, y + 1, w - nw - vw, v->used, v->total, v->total - v->used < v->total / 20);
            fmt_size(a, sizeof(a), v->total - v->used);
            text_right(rp, x + w, y, a, pens[TEXTPEN]);
            y += fh + 2;
        }
        y += 4;
    }
    /* network */
    if (cfg.net) {
        if (!nifs) {
            text(rp, x, y, netmsg[0] ? netmsg : "Network ...", pens[TEXTPEN]);
            y += fh + 2;
        }
        for (i = 0; i < nifs; i++) {
            struct NetIf *f = &ifs[i];
            BOOL up = f->state == SM_Up || f->state == SM_Online;
            /* line 1: name and address (or state) */
            if (f->wireless && f->ssid[0])
                snprintf(a, sizeof(a), "%s %s", f->name, f->ssid);
            else
                snprintf(a, sizeof(a), "%s", f->name);
            text(rp, x, y, a, up ? pens[HIGHLIGHTTEXTPEN] : pens[TEXTPEN]);
            text_right(rp, x + w, y, up ? (f->addr[0] ? f->addr : "no address") : "offline", pens[TEXTPEN]);
            y += fh + 2;
            /* line 2: traffic, and signal for wireless */
            if (up) {
                char r1[16], r2[16];
                fmt_rate(r1, sizeof(r1), f->ratein);
                fmt_rate(r2, sizeof(r2), f->rateout);
                if (f->havebytes)
                    snprintf(a, sizeof(a), "In %s/s  Out %s/s", r1, r2);
                else
                    a[0] = 0;
                text(rp, x + 6, y, a, pens[TEXTPEN]);
                if (f->wireless && f->signal) {
                    /* -90 dBm = 0 bars, -50 dBm = 4 bars */
                    int bars = (f->signal + 90) / 10, k;
                    WORD bx;
                    if (bars < 0) bars = 0;
                    if (bars > 4) bars = 4;
                    snprintf(b, sizeof(b), "%ld", (long)f->signal);
                    bx = x + w - 4 * 4;
                    for (k = 0; k < 4; k++) {
                        WORD bh = 3 + k * (fh - 4) / 3;
                        SetAPen(rp, k < bars ? pens[FILLPEN] : pens[SHADOWPEN]);
                        RectFill(rp, bx + k * 4, y + fh - 1 - bh, bx + k * 4 + 2, y + fh - 1);
                    }
                    text_right(rp, bx - 3, y, b, pens[TEXTPEN]);
                }
            } else
                text(rp, x + 6, y, f->dev, pens[TEXTPEN]);
            y += fh + 2;
        }
    }
    if (widget) {
        /* a frame around the widget */
        SetAPen(rp, pens[SHINEPEN]);
        Move(rp, 0, win->Height - 1); Draw(rp, 0, 0); Draw(rp, win->Width - 1, 0);
        SetAPen(rp, pens[SHADOWPEN]);
        Draw(rp, win->Width - 1, win->Height - 1); Draw(rp, 0, win->Height - 1);
    }
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

/* the menu, made with plain Intuition structures: GadTools'
 * GetVisualInfo() was seen to hang here while the Zorro desktop runs */
#define NITEMS 4
static const char *itemtext[NITEMS] = { "Network Online", "Network Offline", "About...", "Quit" };
static struct Menu menu0;
static struct MenuItem items[NITEMS];
static struct IntuiText itexts[NITEMS];

static struct Menu *make_menus(void)
{
    struct RastPort rp;
    WORD w = 0, h = scr->RastPort.TxHeight + 2, i;
    WORD cmdw = scr->RastPort.TxHeight * 2 + 4;     /* room for Amiga-Q */
    InitRastPort(&rp);
    SetFont(&rp, font);
    for (i = 0; i < NITEMS; i++) {
        WORD l = TextLength(&rp, (STRPTR)itemtext[i], strlen(itemtext[i]));
        if (l > w) w = l;
    }
    w += 8 + cmdw;
    for (i = 0; i < NITEMS; i++) {
        struct IntuiText *t = &itexts[i];
        struct MenuItem *m = &items[i];
        t->FrontPen = dri->dri_Pens[BARDETAILPEN];
        t->BackPen = dri->dri_Pens[BARBLOCKPEN];
        t->DrawMode = JAM1;
        t->LeftEdge = 4;
        t->TopEdge = 1;
        t->ITextFont = scr->Font;
        t->IText = (UBYTE *)itemtext[i];
        m->NextItem = i < NITEMS - 1 ? &items[i + 1] : NULL;
        m->LeftEdge = 0;
        m->TopEdge = i * h + (i >= 2 ? 4 : 0);      /* a gap before About */
        m->Width = w;
        m->Height = h;
        m->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP | (i == 3 ? COMMSEQ : 0);
        m->ItemFill = t;
        m->Command = i == 3 ? 'Q' : 0;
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
    if (savex < 0) {
        savex = scr->Width - wdt - (widget ? 8 : 0) - (widget ? 0 : 24);
        savey = scr->BarHeight + 1 + (widget ? 6 : 0);
    }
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
                      IDCMP_VANILLAKEY,
            TAG_DONE);
    else
        win = OpenWindowTags(NULL,
            WA_PubScreen, (ULONG)scr,
            WA_Left, savex, WA_Top, savey,
            WA_Width, wdt, WA_InnerHeight, h + 2,
            WA_Title, (ULONG)"ZorroMeter",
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
#ifdef ZDEBUG
    {
        struct Window *d = zorro_desktop();
        Printf("open: widget=%ld win=%lx at %ld,%ld %ldx%ld desk=%lx\n", (long)widget, (long)win,
               (long)win->LeftEdge, (long)win->TopEdge, (long)win->Width, (long)win->Height, (long)d);
        Delay(5);
        Printf("hidden=%ld\n", (long)hidden_by_desktop());
        Flush(Output());
    }
#endif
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
        if (win->TopEdge + want > scr->Height)
            MoveWindow(win, 0, scr->Height - want - win->TopEdge);
        ChangeWindowBox(win, win->LeftEdge, win->TopEdge, win->Width, want);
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
    else if (!Stricmp((STRPTR)k, (STRPTR)"WIDTH")) { int w = atoi(v); if (w >= 140 && w <= 600) cfg.width = w; }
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
    static LONG a[9];
    struct RDArgs *rd = ReadArgs((STRPTR)"CPU/K,NET/K,DISKS/K,WIDTH/K,MODE/K,NETUP/K,NETDOWN/K,LEFT/K,TOP/K", a, NULL);
    static const char *k[] = { "CPU", "NET", "DISKS", "WIDTH", "MODE", "NETUP", "NETDOWN", "LEFT", "TOP" };
    int i;
    if (!rd)
        return;
    for (i = 0; i < 9; i++)
        if (a[i])
            apply_tt(k[i], (char *)a[i]);
    FreeArgs(rd);
}

/* the position, kept in ENVARC:ZorroMeter.prefs */
static void load_pos(void)
{
    char buf[64];
    if (GetVar((STRPTR)"ZorroMeter.prefs", (STRPTR)buf, sizeof(buf), GVF_GLOBAL_ONLY) > 0) {
        long x, y;
        if (sscanf(buf, "%ld %ld", &x, &y) == 2) { savex = x; savey = y; }
    }
}

static void save_pos(void)
{
    char buf[32];
    if (!win)
        return;
    snprintf(buf, sizeof(buf), "%ld %ld", (long)win->LeftEdge, (long)win->TopEdge);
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
    ULONG ticks = 0;

    TR("main");
    if (FindPort((STRPTR)"ZorroMeter")) {
        /* already running: nothing to do */
        return 0;
    }
    load_pos();
    if (argc == 0)
        read_tooltypes((struct WBStartup *)argv);
    else
        read_args();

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
        if (cfg.net)
            read_net(0, TRUE);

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
        treq->tr_time.tv_secs = 1;
        treq->tr_time.tv_micro = 0;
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
                dt = (now.tv_secs - last.tv_secs) * 1000000 + now.tv_micro - last.tv_micro;
                last = now;
                ticks++;
                if (cfg.cpu)
                    cpu_sample(dt);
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
                draw();
                treq->tr_node.io_Command = TR_ADDREQUEST;
                treq->tr_time.tv_secs = 1;
                treq->tr_time.tv_micro = 0;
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
                    case IDCMP_MOUSEBUTTONS:
                        if (widget && code == SELECTDOWN) {
                            dragging = TRUE;
                            dx = mx;
                            dy = my;
                        } else if (code == SELECTUP && dragging) {
                            dragging = FALSE;
                            save_pos();
                        } else if (!widget && code == SELECTUP)
                            save_pos();
                        break;
                    case IDCMP_MOUSEMOVE:
                        if (dragging) {
                            WORD nx = win->LeftEdge + mx - dx, ny = win->TopEdge + my - dy;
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
                            ULONG id = it ? ITEMNUM(mc) + 1 : 0;
                            if (id == 1) net_command(TRUE);
                            else if (id == 2) net_command(FALSE);
                            else if (id == 3) about();
                            else if (id == 4) run = FALSE;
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
    if (dri) FreeScreenDrawInfo(scr, dri);
    UnlockPubScreen(NULL, scr);
    return 0;
}
