/*
 * zagent [DIR] - test helper: runs the command files the host writes to
 * DIR/job (default Work:), answers in DIR/job.out and then DIR/job.done.
 * Lines starting with @ are done here (all input goes through input.device,
 * like a real mouse and keyboard); the others are AmigaDOS.
 *   @click X Y [RIGHT] [DOUBLE] [SHIFT] [CTRL] [ALT] [MIDDLE]
 *   @down X Y / @up X Y / @move X Y   (+ RIGHT)
 *   @key CODE [QUAL]     rawkey, hex
 *   @raw CODE [QUAL]     one event: a key down, or up (+80)
 *   @text STRING         typed through the keymap
 *   @wins                the windows of the front screen
 *   @menus               the menu strip of the active window
 *   @pick M I [S]        choose a menu item with the mouse
 *   @front TITLE         activate the window whose title starts so
 *   @mem                 free memory
 *   @wait TICKS
 */
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuitionbase.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/keymap.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static struct IOStdReq *io;
struct Library *KeymapBase;
static BPTR out;
static UWORD held;          /* mouse buttons that are down */

static void send(struct InputEvent *ie)
{
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = ie;
    io->io_Length = sizeof(*ie);
    DoIO((struct IORequest *)io);
}

static void moveto(int x, int y, UWORD q)
{
    struct InputEvent ie;
    struct IEPointerPixel pp;
    memset(&ie, 0, sizeof(ie));
    memset(&pp, 0, sizeof(pp));
    pp.iepp_Screen = IntuitionBase->FirstScreen;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    ie.ie_Class = IECLASS_NEWPOINTERPOS;
    ie.ie_SubClass = IESUBCLASS_PIXEL;
    ie.ie_EventAddress = &pp;
    ie.ie_Qualifier = held | q;
    send(&ie);
}

static void button(UWORD code, BOOL up, UWORD q)
{
    struct InputEvent ie;
    UWORD f = code == IECODE_LBUTTON ? IEQUALIFIER_LEFTBUTTON :
              code == IECODE_RBUTTON ? IEQUALIFIER_RBUTTON : IEQUALIFIER_MIDBUTTON;
    memset(&ie, 0, sizeof(ie));
    if (up) held &= ~f; else held |= f;
    ie.ie_Class = IECLASS_RAWMOUSE;
    ie.ie_Code = up ? code | IECODE_UP_PREFIX : code;
    ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | held | q;
    send(&ie);
}

static UWORD dead, deadq;       /* the accent before the letter: what input.device adds to a real key */

static void rawkey(UWORD code, UWORD q)
{
    static const struct { UWORD bit, key; } mod[] = {
        { IEQUALIFIER_LSHIFT, 0x60 }, { IEQUALIFIER_RSHIFT, 0x61 }, { IEQUALIFIER_CONTROL, 0x63 },
        { IEQUALIFIER_LALT, 0x64 }, { IEQUALIFIER_RALT, 0x65 }, { IEQUALIFIER_LCOMMAND, 0x66 },
        { IEQUALIFIER_RCOMMAND, 0x67 } };
    struct InputEvent ie;
    UWORD on = held;
    int i;
    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWKEY;
    for (i = 0; i < 7; i++)
        if (q & mod[i].bit) {
            on |= mod[i].bit;
            ie.ie_Code = mod[i].key; ie.ie_Qualifier = on; send(&ie);
        }
    ie.ie_Qualifier = on;
    ie.ie_Prev1DownCode = dead; ie.ie_Prev1DownQual = deadq;
    ie.ie_Code = code; send(&ie);
    Delay(1);
    ie.ie_Code = code | IECODE_UP_PREFIX; send(&ie);
    for (i = 6; i >= 0; i--)
        if (q & mod[i].bit) {
            on &= ~mod[i].bit;
            ie.ie_Code = mod[i].key | IECODE_UP_PREFIX; ie.ie_Qualifier = on; send(&ie);
        }
}

static void text(const char *s)
{
    UBYTE b[8];
    for (; *s; s++) {
        LONG n = MapANSI((STRPTR)s, 1, (STRPTR)b, 3, NULL), i;
        for (i = 0; i < n; i++)
        {
            rawkey(b[i * 2], b[i * 2 + 1]);
            dead = i + 1 < n ? b[i * 2] : 0; deadq = i + 1 < n ? b[i * 2 + 1] : 0;
        }
    }
}

static void windows(void)
{
    struct Screen *s;
    struct Window *w;
    ULONG l = LockIBase(0);
    static char buf[6000];
    int n = 0, z;
    struct Layer *la;
    s = IntuitionBase->FirstScreen;
    n += sprintf(buf + n, "SCREEN %d %d %d %s\n", s->Width, s->Height, s->BarHeight + 1, s->Title ? (char *)s->Title : "");
    /* front to back, by the layers */
    for (la = s->LayerInfo.top_layer; la && n < 5600; la = la->back)
        if ((w = (struct Window *)la->Window) && w->RPort->Layer == la) {
            struct Gadget *g = w->FirstGadget;
            int gn = 0;
            for (; g; g = g->NextGadget) gn++;
            n += sprintf(buf + n, "WIN %d %d %d %d %s%s%s%s%s g%d |%s\n", w->LeftEdge, w->TopEdge, w->Width, w->Height,
                w == IntuitionBase->ActiveWindow ? "A" : "-", w->Flags & WFLG_BACKDROP ? "B" : "-",
                w->MenuStrip ? "M" : "-", w->Flags & WFLG_CLOSEGADGET ? "C" : "-", w->FirstRequest ? "R" : "-", gn,
                w->Title ? (char *)w->Title : "");
        }
    UnlockIBase(l);
    for (z = 0; z < n; z++) if ((UBYTE)buf[z] == 0xA0) buf[z] = ' ';
    Write(out, buf, n);
}

static const char *itext(struct MenuItem *it)
{
    if (!(it->Flags & ITEMTEXT)) return "(image)";
    return it->ItemFill ? (char *)((struct IntuiText *)it->ItemFill)->IText : "";
}

static void iline(int m, int i, int s, struct MenuItem *it)
{
    char b[200];
    sprintf(b, "%d %d %d %s%s%s%s |%.100s\n", m, i, s, it->Flags & ITEMENABLED ? "E" : "-", it->Flags & CHECKIT ? "K" : "-",
            it->Flags & CHECKED ? "X" : "-", it->SubItem ? "S" : "-", itext(it));
    Write(out, b, strlen(b));
}

static void menus(void)
{
    struct Window *w = IntuitionBase->ActiveWindow;
    struct Menu *m;
    struct MenuItem *it, *su;
    int a, b, c;
    char l[100];
    if (!w || !w->MenuStrip) { Write(out, "none\n", 5); return; }
    for (a = 0, m = w->MenuStrip; m; m = m->NextMenu, a++) {
        sprintf(l, "MENU %d %s |%.60s\n", a, m->Flags & MENUENABLED ? "E" : "-", (char *)m->MenuName);
        Write(out, l, strlen(l));
        for (b = 0, it = m->FirstItem; it; it = it->NextItem, b++) {
            iline(a, b, -1, it);
            for (c = 0, su = it->SubItem; su; su = su->NextItem, c++)
                iline(a, b, c, su);
        }
    }
}

static void pick(int a, int b, int c)
{
    struct Window *w = IntuitionBase->ActiveWindow;
    struct Menu *m;
    struct MenuItem *it, *su = NULL;
    int x, y, sx = 0, sy = 0, ox, oy, i;
    if (!w || !(m = w->MenuStrip)) { Write(out, "no menu\n", 8); return; }
    while (a-- && m) m = m->NextMenu;
    if (!m) { Write(out, "no title\n", 9); return; }
    for (i = b, it = m->FirstItem; i-- && it;) it = it->NextItem;
    if (!it) { Write(out, "no item\n", 8); return; }
    if (c >= 0) for (i = c, su = it->SubItem; i-- && su;) su = su->NextItem;
    if (c >= 0 && !su) { Write(out, "no sub\n", 7); return; }
    moveto(m->LeftEdge + 8, 3, 0); Delay(1);
    button(IECODE_RBUTTON, FALSE, 0); Delay(4);
    ox = m->LeftEdge; oy = w->WScreen->BarHeight + 1;
    x = ox + it->LeftEdge + (su ? 20 : it->Width / 2); y = oy + it->TopEdge + it->Height / 2 + 1;
    moveto(m->LeftEdge + 8, oy + 2, 0); Delay(1);
    moveto(ox + it->LeftEdge + 20, y, 0); Delay(2);
    if (su) {
        sx = ox + it->LeftEdge + su->LeftEdge; sy = oy + it->TopEdge + su->TopEdge + su->Height / 2 + 1;
        moveto(ox + it->LeftEdge + it->Width - 6, y, 0); Delay(3);
        if (sx + su->Width > w->WScreen->Width) sx = w->WScreen->Width - su->Width;
        moveto(sx + su->Width / 2, y, 0); Delay(2);
        moveto(sx + su->Width / 2, sy, 0); Delay(2);
    } else {
        moveto(x, y, 0); Delay(2);
    }
    button(IECODE_RBUTTON, TRUE, 0); Delay(2);
}

static void front(const char *t)
{
    struct Window *w;
    ULONG l = LockIBase(0);
    for (w = IntuitionBase->FirstScreen->FirstWindow; w; w = w->NextWindow)
        if (w->Title && !strncmp((char *)w->Title, t, strlen(t))) break;
    UnlockIBase(l);
    if (w) { WindowToFront(w); ActivateWindow(w); Delay(5); }
    else Write(out, "no window\n", 10);
}

/* the first hunk of each CLI program whose name ends so */
/* CTRL C to the programs of that name */
static void brk(const char *name)
{
    int n, k = strlen(name);
    for (n = 1; n < 40; n++) {
        struct Process *p;
        struct CommandLineInterface *cli;
        Forbid();
        if ((p = FindCliProc(n)) && (cli = BADDR(p->pr_CLI)) && cli->cli_CommandName && cli->cli_Module) {
            UBYTE *b = BADDR(cli->cli_CommandName);
            if (b[0] >= k && !strncmp((char *)b + 1 + b[0] - k, name, k)) Signal((struct Task *)p, SIGBREAKF_CTRL_C);
        }
        Permit();
    }
}

static void segs(const char *name)
{
    int n, k = strlen(name);
    char c[120], l[80];
    for (n = 1; n < 40; n++) {
        struct Process *p = FindCliProc(n);
        struct CommandLineInterface *cli;
        if (!p || !(cli = BADDR(p->pr_CLI)) || !cli->cli_CommandName) continue;
        {
            UBYTE *b = BADDR(cli->cli_CommandName);
            int z = b[0] < 119 ? b[0] : 119;
            memcpy(c, b + 1, z); c[z] = 0;
            if (z >= k && !strcmp(c + z - k, name) && cli->cli_Module) {
                ULONG *s = BADDR(cli->cli_Module);
                sprintf(l, "SEG %08x %u\n", (unsigned)(s + 1), (unsigned)s[-1]);
                Write(out, l, strlen(l));
            }
        }
    }
}

static void builtin(char *l)
{
    char c[16] = "", f[80] = "";
    int x = 0, y = 0, n;
    UWORD q = 0, b;
    if (!strncmp(l, "text ", 5)) { text(l + 5); return; }
    if (!strncmp(l, "front ", 6)) { front(l + 6); return; }
    if (!strncmp(l, "key ", 4)) {
        unsigned k = 0, m = 0;
        sscanf(l + 4, "%x %x", &k, &m); rawkey(k, m); return;
    }
    if (!strncmp(l, "raw ", 4)) {       /* one event, nothing with it */
        unsigned int k = 0, m = 0;
        struct InputEvent ie;
        sscanf(l + 4, "%x %x", &k, &m);
        memset(&ie, 0, sizeof(ie));
        ie.ie_Class = IECLASS_RAWKEY; ie.ie_Code = k; ie.ie_Qualifier = m;
        send(&ie); return;
    }
    if (!strncmp(l, "pick ", 5)) {
        int s = -1;
        sscanf(l + 5, "%d %d %d", &x, &y, &s); pick(x, y, s); return;
    }
    if (!strncmp(l, "wait ", 5)) { Delay(atoi(l + 5)); return; }
    if (!strncmp(l, "break ", 6)) { brk(l + 6); return; }
    if (!strncmp(l, "eat ", 4)) {       /* take memory until so many KB are left, in no piece larger; 0: give it back */
        static ULONG *eaten; ULONG left = atoi(l + 4) * 1024, *m, z;
        if (!left) { while ((m = eaten)) { eaten = (ULONG *)m[0]; FreeMem(m, m[1]); } return; }
        for (z = 16 << 20; z >= 1024; z >>= 1)
            while (AvailMem(MEMF_ANY) > left + z && (m = AllocMem(z, MEMF_ANY))) { m[0] = (ULONG)eaten; m[1] = z; eaten = m; }
        return;
    }
    if (!strncmp(l, "seg ", 4)) { segs(l + 4); return; }
    if (!strcmp(l, "wins")) { windows(); return; }
    if (!strcmp(l, "menus")) { menus(); return; }
    if (!strcmp(l, "mem")) {
        sprintf(f, "MEM %lu %lu %lu\n", AvailMem(MEMF_ANY), AvailMem(MEMF_CHIP), AvailMem(MEMF_LARGEST));
        Write(out, f, strlen(f)); return;
    }
    sscanf(l, "%15s %d %d %79[^\n]", c, &x, &y, f);
    if (strstr(f, "SHIFT")) q |= IEQUALIFIER_LSHIFT;
    if (strstr(f, "CTRL")) q |= IEQUALIFIER_CONTROL;
    if (strstr(f, "ALT")) q |= IEQUALIFIER_LALT;
    b = strstr(f, "RIGHT") ? IECODE_RBUTTON : strstr(f, "MIDDLE") ? IECODE_MBUTTON : IECODE_LBUTTON;
    moveto(x, y, q); Delay(1);
    if (!strcmp(c, "down")) button(b, FALSE, q);
    else if (!strcmp(c, "up")) button(b, TRUE, q);
    else if (!strcmp(c, "click"))
        for (n = strstr(f, "DOUBLE") ? 2 : 1; n--;) {
            button(b, FALSE, q); Delay(2); button(b, TRUE, q); Delay(2);
        }
}

static char dir[100] = "Work:", buf[32000], script[32000];

static char *pathof(const char *n)
{
    static char p[4][120]; static int k;
    char *r = p[k++ & 3];
    strcpy(r, dir); AddPart((STRPTR)r, (STRPTR)n, 120);
    return r;
}

static void dos(void)
{
    static int no;
    BPTR f;
    char n[40], c[80];
    if (!script[0]) return;
    memmove(script + 11, script, strlen(script) + 1); memcpy(script, "FailAt 999\n", 11);
    sprintf(n, "T:zag%lx-%d", (ULONG)FindTask(NULL), no++);
    if ((f = Open((STRPTR)n, MODE_NEWFILE))) {
        Write(f, script, strlen(script)); Close(f);
        sprintf(c, "Execute %s", n);
        SystemTags((STRPTR)c, SYS_Input, (ULONG)Open((STRPTR)"NIL:", MODE_OLDFILE), SYS_Output, (ULONG)out,
                   NP_StackSize, 32768, TAG_DONE);
        DeleteFile((STRPTR)n);
    }
    script[0] = 0;
}

int main(int argc, char **argv)
{
    struct MsgPort *port = CreateMsgPort();
    struct Process *me = (struct Process *)FindTask(NULL);
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    if (argc > 1) strcpy(dir, argv[1]);
    if (!io || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) return 20;
    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37);
    me->pr_WindowPtr = (APTR)-1;
    SetTaskPri((struct Task *)me, 3);
    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        BPTR f = Open((STRPTR)pathof("job"), MODE_OLDFILE);
        LONG n;
        char *l, *e;
        if (!f) { Delay(2); continue; }
        n = Read(f, buf, sizeof(buf) - 1); Close(f);
        if (n < 0) n = 0;
        buf[n] = 0;
        DeleteFile((STRPTR)pathof("job"));
        /* (on CaffeineOS the host's folder now and then refuses: again, or the answer is lost) */
        for (n = 0; !(out = Open((STRPTR)pathof("job.out"), MODE_NEWFILE)) && n < 100; n++) Delay(2);
        script[0] = 0;
        for (l = buf; *l; l = e) {
            if ((e = strchr(l, '\n'))) *e++ = 0; else e = l + strlen(l);
            if (*l == '@') { dos(); builtin(l + 1); }
            else { strcat(script, l); strcat(script, "\n"); }
        }
        dos();
        Close(out);
        if ((f = Open((STRPTR)pathof("job.done"), MODE_NEWFILE))) Close(f);
    }
    return 0;
}
