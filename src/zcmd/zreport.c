/*
 * zreport [TO file] [SHOW] - what a report of a fault needs to know about this Amiga: AmigaOS, processor, memory,
 * screen, boards, and the versions of the libraries and programs Zorro works with.
 *
 * It is C:zreport, and the same program is ZorroReport next to Zorro (Project > System Report...). Started without a
 * Shell, or with SHOW, it writes RAM:Zorro-Report.txt and opens it.
 *
 * It opens no library to look at it (some start a whole TCP/IP stack): what is in memory says its version itself, the
 * others are read as files. Names of people, disks, servers and files are left out, and so are addresses.
 *
 * For Install-Zorro: VERSION file prints the version of a program; OLDER file other: RC 5 when file is older.
 */
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <graphics/gfxbase.h>
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/configvars.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/expansion.h>
#include <proto/utility.h>
#include <stdarg.h>
#include "zcmd.h"
#include "../zorro.h"
#include "../webpaths.h"

static const char ver[] __attribute__((used)) = "$VER: zreport 1.0 (" ZORRO_DATE ")";

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct ExpansionBase *ExpansionBase;

/* ------------------------------------------------------------------ */
/* the text                                                            */

#define TEXT_MAX 12000
static char *text;
static ULONG tlen;

static void put(const char *fmt, ...)
{
    va_list ap;
    int n;
    if (tlen >= TEXT_MAX - 1)
        return;
    va_start(ap, fmt);
    n = vsnprintf(text + tlen, TEXT_MAX - tlen, fmt, ap);
    va_end(ap);
    if (n > 0)
        tlen += n;
    if (tlen > TEXT_MAX - 1)
        tlen = TEXT_MAX - 1;
}

static void row(const char *what, const char *val)
{
    put("  %-26s %s\n", what, val);
}

/* ------------------------------------------------------------------ */
/* versions                                                            */

#define BLOCK 16384
#define OVER  160                       /* kept from the block before: a version may lie across */
static UBYTE *block;

static BOOL same_ci(const UBYTE *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        UBYTE x = a[i], y = (UBYTE)b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y)
            return FALSE;
    }
    return TRUE;
}

/* from at, past spaces, up to the next one: "47.24"; FALSE: no number there, or it goes on after end */
static BOOL take_number(const UBYTE *at, const UBYTE *end, char *out, ULONG len)
{
    ULONG n = 0;
    while (at < end && *at == ' ')
        at++;
    if (at >= end || *at < '0' || *at > '9')
        return FALSE;
    while (at < end && *at > ' ' && *at < 127 && *at != '(' && n < len - 1)
        out[n++] = *at++;
    out[n] = 0;
    if (at >= end)
        out[0] = 0;
    return at < end;
}

/* the version in a file: "$VER: name 1.2", else "name 1.2" (the id string of a library), else the whole number of
 * its resident tag. TRUE: the file is there (out may be empty) */
static BOOL file_version(const char *path, char *out, ULONG len)
{
    const char *name = (const char *)FilePart((STRPTR)path);
    int nlen = strlen(name);
    char id[24];
    LONG have = 0, n, i, res = -1;
    BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
    out[0] = id[0] = 0;
    if (!fh)
        return FALSE;
    while ((n = Read(fh, block + have, BLOCK - have)) > 0) {
        LONG end = have + n;            /* the last bytes are looked at again with the next block */
        for (i = 0; i < end - 4; i++) {
            UBYTE c = block[i];
            if (c == '$' && !memcmp(block + i, "$VER:", 5)) {
                LONG k = i + 5;
                while (k < end && block[k] == ' ') k++;
                while (k < end && block[k] > ' ') k++;          /* the name */
                if (take_number(block + k, block + end, out, len)) {
                    Close(fh);
                    return TRUE;
                }
            } else if (c == 0x4A && block[i + 1] == 0xFC && !(i & 1) && res < 0 && i + 12 < end &&
                       block[i + 11] && (block[i + 12] == NT_LIBRARY || block[i + 12] == NT_DEVICE))
                res = block[i + 11];
            else if (!id[0] && nlen > 3 && i + nlen + 2 < end && (c | 32) == (name[0] | 32) &&
                     block[i + nlen] == ' ' && same_ci(block + i, name, nlen))
                take_number(block + i + nlen, block + end, id, sizeof(id));
        }
        have = end < OVER ? end : OVER;
        memmove(block, block + end - have, have);
        if (ctrl_c())
            break;
    }
    Close(fh);
    if (id[0])
        snprintf(out, len, "%s", id);
    else if (res > 0)
        snprintf(out, len, "%ld", (long)res);
    return TRUE;
}

static BOOL in_memory(struct List *l, const char *name, UWORD *v, UWORD *r)
{
    struct Library *b;
    Forbid();
    if ((b = (struct Library *)FindName(l, (STRPTR)name))) {
        *v = b->lib_Version;
        *r = b->lib_Revision;
    }
    Permit();
    return b != NULL;
}

/* -1, 0, 1: a is older, the same, newer. "0.17.0.1-beta" counts up to the "-" */
static int compare(const char *a, const char *b)
{
    int i;
    for (i = 0; i < 6; i++) {
        ULONG x = 0, y = 0;
        while (*a >= '0' && *a <= '9') x = x * 10 + *a++ - '0';
        while (*b >= '0' && *b <= '9') y = y * 10 + *b++ - '0';
        if (x != y)
            return x < y ? -1 : 1;
        if (*a == '.') a++; else a = "";
        if (*b == '.') b++; else b = "";
    }
    return 0;
}

static void component(const char *name, const char *path, struct List *list)
{
    char v[32], line[80];
    UWORD ver, rev;
    if (list && in_memory(list, (char *)FilePart((STRPTR)name), &ver, &rev))
        snprintf(line, sizeof(line), "%u.%u  in use", ver, rev);
    else if (file_version(path, v, sizeof(v)))
        snprintf(line, sizeof(line), "%s", v[0] ? v : "there, version not known");
    else
        strcpy(line, "-");
    row((char *)FilePart((STRPTR)name), line);
}

/* ------------------------------------------------------------------ */
/* the machine                                                         */

static void machine(void)
{
    UWORD f = SysBase->AttnFlags, v = 0, r = 0;
    UWORD *rom = (UWORD *)0xf8000cUL;
    char b[80];
    const char *os = NULL, *host;
    struct Library *vl;

    put("System\n");
    if ((vl = OpenLibrary((STRPTR)"version.library", 0))) {
        v = vl->lib_Version;
        r = vl->lib_Revision;
        CloseLibrary(vl);
    }
    switch (v) {
    case 40: os = "3.1"; break;
    case 44: os = "3.5"; break;
    case 45: os = "3.9"; break;
    case 46: os = "3.1.4"; break;
    case 47: os = "3.2"; break;
    }
    if (os) snprintf(b, sizeof(b), "%s (Workbench %u.%u)", os, v, r);
    else snprintf(b, sizeof(b), "Workbench %u.%u", v, r);
    row("AmigaOS", b);
    if (rom[0] >= 33 && rom[0] < 100) snprintf(b, sizeof(b), "%u.%u", rom[0], rom[1]);
    else snprintf(b, sizeof(b), "exec %u", SysBase->LibNode.lib_Version);
    row("Kickstart", b);
    {
        struct { struct SignalSemaphore s; } *sp;       /* SetPatch says its version in a semaphore */
        Forbid();
        sp = (APTR)FindSemaphore((STRPTR)"\253 SetPatch \273");
        if (sp) {
            UWORD *p = (UWORD *)(sp + 1);               /* MinList, then version and revision */
            snprintf(b, sizeof(b), "%u.%u", p[6], p[7]);
        }
        Permit();
        row("SetPatch", sp ? b : "not run");
    }
    row("Processor", f & AFF_FPGA ? "68080" : f & AFF_68060 ? (f & AFF_FPU40 ? "68060" : "68LC060") :
        f & AFF_68040 ? (f & AFF_FPU40 ? "68040" : "68LC040") : f & AFF_68030 ? "68030" : f & AFF_68020 ? "68020" : "68000");
    row("FPU", f & AFF_FPU40 ? "in the processor" : f & AFF_68882 ? "68882" : f & AFF_68881 ? "68881" : "none");
    row("Chips", (GfxBase->ChipRevBits0 & (GFXF_AA_ALICE | GFXF_AA_LISA)) == (GFXF_AA_ALICE | GFXF_AA_LISA) ? "AGA" :
        GfxBase->ChipRevBits0 & (GFXF_HR_DENISE | GFXF_HR_AGNUS) ? "ECS" : "OCS");
    row("Video", GfxBase->DisplayFlags & PAL ? "PAL" : "NTSC");
    Forbid();
    host = FindName(&SysBase->ResourceList, (STRPTR)"devicetree.resource") ? "Emu68 (PiStorm)" :
           FindName(&SysBase->ResourceList, (STRPTR)"uae.resource") ? "UAE (emulator)" : NULL;
    Permit();
    row("Runs on", host ? host : "a real Amiga, or not known");
}

static void mem_row(const char *what, ULONG type)
{
    char b[80], t[16], f[16], l[16];
    human(t, sizeof(t), 0, AvailMem(type | MEMF_TOTAL));
    human(f, sizeof(f), 0, AvailMem(type));
    human(l, sizeof(l), 0, AvailMem(type | MEMF_LARGEST));
    snprintf(b, sizeof(b), "%s, free %s, largest piece %s", t, f, l);
    row(what, b);
}

static void screen(void)
{
    struct Screen *s = LockPubScreen(NULL);
    char b[120];
    put("\nScreen\n");
    if (!s) {
        row("Size", "no screen");
        return;
    }
    {
        ULONG id = GetVPModeID(&s->ViewPort);
        struct NameInfo ni;
        ULONG w = GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH);
        snprintf(b, sizeof(b), "%d x %d, %lu bit", s->Width, s->Height, (unsigned long)w);
        row("Size", b);
        if (GetDisplayInfoData(NULL, (UBYTE *)&ni, sizeof(ni), DTAG_NAME, id) > 0)
            snprintf(b, sizeof(b), "%.32s ($%08lx)", (char *)ni.Name, (unsigned long)id);
        else
            snprintf(b, sizeof(b), "$%08lx", (unsigned long)id);
        row("Mode", b);
        snprintf(b, sizeof(b), "%u and %u points high", s->Font->ta_YSize, GfxBase->DefaultFont->tf_YSize);
        row("Fonts", b);
        row("Kind", GetBitMapAttr(s->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD ? "the Amiga's chips" : "graphics card (RTG)");
    }
    UnlockPubScreen(NULL, s);
}

static void boards(void)
{
    struct ConfigDev *c = NULL;
    char b[80], s[16];
    int n = 0;
    put("\nBoards (maker/product)\n");
    while (ExpansionBase && n < 16 && (c = FindConfigDev(c, -1, -1))) {
        human(s, sizeof(s), 0, (ULONG)c->cd_BoardSize);
        snprintf(b, sizeof(b), "%u/%u", c->cd_Rom.er_Manufacturer, c->cd_Rom.er_Product);
        row(b, s);
        n++;
    }
    if (!n)
        row("none", "");
}

/* size, room and file system of SYS: (the name of the disk stays out) */
static void system_disk(void)
{
    struct InfoData *id = AllocDosObject(DOS_FIB, NULL);        /* longword aligned, and bigger */
    BPTR l = Lock((STRPTR)"SYS:", SHARED_LOCK);
    char b[80], t[16], f[16], fs[8];
    if (id && l && Info(l, id)) {
        ULONG bs = id->id_BytesPerBlock, tot = id->id_NumBlocks, fr = tot - id->id_NumBlocksUsed, d = id->id_DiskType, sh = 0;
        while (bs > 1) { bs >>= 1; sh++; }                       /* blocks are a power of two */
        human(t, sizeof(t), sh ? tot >> (32 - sh) : 0, tot << sh);
        human(f, sizeof(f), sh ? fr >> (32 - sh) : 0, fr << sh);
        if ((d & 255) < 32) snprintf(fs, sizeof(fs), "%c%c%c\\%lu", (char)(d >> 24), (char)(d >> 16), (char)(d >> 8), (unsigned long)(d & 255));
        else snprintf(fs, sizeof(fs), "%c%c%c%c", (char)(d >> 24), (char)(d >> 16), (char)(d >> 8), (char)d);
        snprintf(b, sizeof(b), "%s, free %s, %s, blocks of %ld", t, f, fs, (long)id->id_BytesPerBlock);
        row("System disk", b);
    }
    if (l) UnLock(l);
    if (id) FreeDosObject(DOS_FIB, id);
}

static const char *zorro_dir(void)
{
    BPTR l;
    if ((l = Lock((STRPTR)"PROGDIR:Zorro", SHARED_LOCK))) {
        UnLock(l);
        return "PROGDIR:";
    }
    return "SYS:Utilities/";
}

static BOOL browser(char *path, ULONG len)
{
    static const char *usual[] = { WEB_USUAL, NULL };
    LONG n = GetVar((STRPTR)"Zorro/Browser", (STRPTR)path, len, 0);
    BPTR l;
    int i;
    while (n > 0 && (path[n - 1] == '\n' || path[n - 1] == ' '))
        path[--n] = 0;
    for (i = -1; i < 0 || usual[i]; i++) {
        if (i >= 0)
            snprintf(path, len, "%s", usual[i]);
        else if (n <= 0)
            continue;
        if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
            UnLock(l);
            return TRUE;
        }
    }
    return FALSE;
}

static void report(void)
{
    static const char *const own[] = { "Zorro", "Zorro.sftp", "Zorro.smb", "Zorro.text", "Zorro.tools", "ZorroMeter", "ZorroNet", "ZorroTheme",
                                       "ZorroUpdate", "ZorroClip", "ZorroDisk", "ZorroHistory", "ZorroShot", "ZorroKeys", NULL };
    static const char *const libs[] = { "exec.library", "dos.library", "intuition.library", "graphics.library", "icon.library", "workbench.library",
                                        "gadtools.library", "asl.library", "datatypes.library", "locale.library", "diskfont.library", "rexxsyslib.library",
                                        "gadgets/layout.gadget", "gadgets/listbrowser.gadget", "gadgets/button.gadget", "gadgets/string.gadget",
                                        "gadgets/clicktab.gadget", "gadgets/chooser.gadget", "arexx.class", "window.class",
                                        "Picasso96API.library", "cybergraphics.library",
                                        "bsdsocket.library", "amisslmaster.library", "xadmaster.library", "muimaster.library", NULL };
    static const char *const cmds[] = { "LhA", "Zip", "DAControl", "zopen", "zweb", NULL };
    char p[ZC_PATH], v[32];
    const char *dir = zorro_dir();
    int i;

    put("Zorro system report\n(no names of people, disks, servers or files, and no addresses)\n\n");
    machine();
    put("\nMemory\n");
    mem_row("Chip", MEMF_CHIP);
    mem_row("Fast", MEMF_FAST);
    system_disk();
    screen();
    boards();
    put("\nZorro\n");
    for (i = 0; own[i]; i++) {
        snprintf(p, sizeof(p), "%s%s", dir, own[i]);
        if (strchr(own[i], '.')) {                      /* they have no version of their own */
            BPTR l = Lock((STRPTR)p, SHARED_LOCK);
            row(own[i], l ? "there" : "-");
            if (l) UnLock(l);
        } else
            component(own[i], p, NULL);
    }
    put("\nLibraries\n");
    for (i = 0; libs[i]; i++) {
        snprintf(p, sizeof(p), "LIBS:%s", libs[i]);
        component(libs[i], p, &SysBase->LibList);
    }
    component("ahi.device", "DEVS:ahi.device", &SysBase->DeviceList);
    component("trackfile.device", "DEVS:trackfile.device", &SysBase->DeviceList);
    put("\nPrograms\n");
    for (i = 0; cmds[i]; i++) {
        snprintf(p, sizeof(p), "C:%s", cmds[i]);
        component(cmds[i], p, NULL);
    }
    if (browser(p, sizeof(p))) {
        file_version(p, v, sizeof(v));
        row(!Stricmp(FilePart((STRPTR)p), (STRPTR)"Tachyon") ? "Tachyon" : "Another web browser", v[0] ? v : "there, version not known");
    } else
        row("Web browser", "-");
    put("\n- : not installed\n");
}

/* ------------------------------------------------------------------ */

static void tell(BOOL shell, const char *s)
{
    if (shell)
        say_err("zreport", s, NULL);
    else {
        struct EasyStruct es = { sizeof(es), 0, (STRPTR)"Zorro - System Report", (STRPTR)"%s", (STRPTR)"OK" };
        EasyRequest(NULL, &es, NULL, (ULONG)s);
    }
}

static BOOL write_to(const char *name)
{
    BPTR fh = Open((STRPTR)name, MODE_NEWFILE);
    BOOL ok;
    if (!fh)
        return FALSE;
    ok = Write(fh, text, tlen) == (LONG)tlen;
    if (!Close(fh))
        ok = FALSE;
    if (!ok)
        DeleteFile((STRPTR)name);
    return ok;
}

static BOOL show(const char *name)
{
    char cmd[ZC_PATH + 40], q[ZC_PATH + 8];
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)"NIL:", MODE_NEWFILE);
    BPTR l = Lock((STRPTR)"SYS:Utilities/MultiView", SHARED_LOCK);
    BOOL ok;
    if (l)
        UnLock(l);
    quoted(q, sizeof(q), name);
    snprintf(cmd, sizeof(cmd), "SYS:Utilities/MultiView %s", q);
    ok = l && in && out && SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, SYS_Asynch, TRUE, NP_StackSize, 32768, TAG_DONE) != -1;
    if (!ok) {
        if (in) Close(in);
        if (out) Close(out);
    }
    return ok;
}

int main(int argc, char **argv)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR win = me->pr_WindowPtr;
    LONG args[5] = { 0, 0, 0, 0, 0 };
    struct RDArgs *rd = NULL;
    BOOL shell = argc > 0;
    char name[ZC_PATH], v[2][32];
    int rc = RETURN_FAIL, i;

    if (shell && !(rd = ReadArgs((STRPTR)"TO/K,SHOW/S,VERSION/K,OLDER/K,THAN/K", args, NULL))) {
        PrintFault(IoErr(), (STRPTR)"zreport");
        return RETURN_FAIL;
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    ExpansionBase = (struct ExpansionBase *)OpenLibrary((STRPTR)"expansion.library", 0);
    me->pr_WindowPtr = (APTR)-1;                        /* no "please insert volume" */
    text = AllocVec(TEXT_MAX, MEMF_ANY | MEMF_CLEAR);
    block = AllocVec(BLOCK, MEMF_ANY);
    if (!text || !block || !IntuitionBase || !GfxBase) {
        if (IntuitionBase)
            tell(shell, "not enough memory");
    } else if (args[2]) {
        if (!file_version((char *)args[2], v[0], sizeof(v[0])))
            rc = RETURN_ERROR;
        else {
            rc = v[0][0] ? RETURN_OK : RETURN_WARN;
            FPuts(Output(), (STRPTR)(v[0][0] ? v[0] : "?"));
            FPutC(Output(), '\n');
        }
    } else if (args[3]) {
        if (!args[4]) {
            say_err("zreport", "OLDER wants THAN", NULL);
        } else if (!file_version((char *)args[3], v[0], sizeof(v[0])) || !file_version((char *)args[4], v[1], sizeof(v[1])))
            rc = RETURN_ERROR;
        else
            rc = compare(v[0], v[1]) < 0 ? RETURN_WARN : RETURN_OK;
    } else {
        report();
        if (shell && !args[0] && !args[1]) {
            rc = Write(Output(), text, tlen) == (LONG)tlen ? RETURN_OK : RETURN_FAIL;
        } else {
            BOOL ok;
            snprintf(name, sizeof(name), "%s", args[0] ? (char *)args[0] : "RAM:Zorro-Report.txt");
            ok = write_to(name);
            /* an older one may still be open in MultiView */
            for (i = 2; !ok && !args[0] && i < 10; i++) {
                snprintf(name, sizeof(name), "RAM:Zorro-Report-%d.txt", i);
                ok = write_to(name);
            }
            if (!ok)
                tell(shell, "The report could not be written.");
            else {
                rc = RETURN_OK;
                if ((args[1] || !shell) && !show(name)) {
                    char m[ZC_PATH + 80];
                    snprintf(m, sizeof(m), "The report is in\n%s\n\n(SYS:Utilities/MultiView, which shows it, did not start.)", name);
                    tell(FALSE, m);
                }
            }
        }
    }
    me->pr_WindowPtr = win;
    if (text) FreeVec(text);
    if (block) FreeVec(block);
    if (ExpansionBase) CloseLibrary((struct Library *)ExpansionBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    if (rd) FreeArgs(rd);
    return rc;
}
