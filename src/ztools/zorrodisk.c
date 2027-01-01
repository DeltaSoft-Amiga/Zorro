/*
 * ZorroDisk - three things about disks in one window
 *
 *  Space        what takes the room in a drawer or on a disk, the biggest first, with bars
 *  Floppy (ADF) a floppy disk to an ADF file and back, every track read again after it is written; new empty ADF files
 *  Duplicates   files with the same contents (compared byte by byte), and the checksum of a file
 *
 * ZorroDisk [SPACE|FLOPPY|DUPLICATES] [PATH]. One task: long work looks at the window ten times a second (step()).
 */
#define ZT_NAME "ZorroDisk"
#define ZT_PORT "ZORRODISK"
#include "zt.h"
#include <gadgets/clicktab.h>
#include <gadgets/fuelgauge.h>
#include <devices/trackdisk.h>
#include <graphics/gfxmacros.h>
#include <libraries/gadtools.h>
#include <proto/clicktab.h>
#include <proto/fuelgauge.h>
#include "hash.h"
#include "adf.h"

struct IClass *sf_class(void);
struct IClass *nf_class(void);
void sf_cleanup(void);
void gui_pasted(void) {}
#include "../strfield.h"

static const char ver[] __attribute__((used)) = "$VER: ZorroDisk 1.1 (1.1.2027)";

enum { G_TABS = 1, G_SPATH, G_SPICK, G_SCAN, G_SLIST, G_SUP, G_SENTER, G_SSHOW, G_SINFO,
       G_FDRIVE, G_FPATH, G_FPICK, G_FVERIFY, G_FREAD, G_FWRITE, G_NNAME, G_NSIZE, G_NKIND, G_NMAKE,
       G_DPATH, G_DPICK, G_DFIND, G_DLIST, G_DMARK, G_DSHOW, G_DDEL, G_CFILE, G_CPICK, G_CKIND, G_CCALC, G_CSUM, G_CWANT,
       G_GAUGE, G_STOP, G_STATUS, G_LAST };

static struct Gadget *gad[G_LAST];
static Object *page;
static BOOL broken, leaving, busy;      /* Stop; the window's close gadget; long work is on */
static char msg[256];

/* ------------------------------------------------------------------ */
/* gadgets                                                             */

static void setp(int g, ULONG tag, ULONG val)
{
    if (g >= G_GAUGE)
        SetGadgetAttrs(gad[g], w, NULL, tag, val, TAG_DONE);
    else
        SetPageGadgetAttrs(gad[g], page, w, NULL, tag, val, TAG_DONE);
}

static ULONG get(int g, ULONG tag)
{
    ULONG v = 0;
    GetAttr(tag, (Object *)gad[g], &v);
    return v;
}

static void get_str(int g, char *out, ULONG len)
{
    char *s = (char *)get(g, STRINGA_TextVal);
    strncpy(out, s ? s : "", len - 1);
    out[len - 1] = 0;
}

static void status(const char *s)
{
    static char now[256];
    ULONG n = 0;
    for (; *s && n < sizeof(now) - 2; s++) {
        if (*s == '_')                  /* a button underlines what follows one */
            now[n++] = '_';
        now[n++] = *s;
    }
    now[n] = 0;
    setp(G_STATUS, GA_Text, (ULONG)now);
}

static void gauge(ULONG at, ULONG of)
{
    while (of > 0xFFFFFF) {
        of >>= 1;
        at >>= 1;
    }
    setp(G_GAUGE, FUELGAUGE_Level, of ? at * 100 / of : 0);
}

static ULONG ticks(void)
{
    struct DateStamp d;
    DateStamp(&d);
    return (ULONG)d.ds_Minute * 3000 + d.ds_Tick;
}

/* FALSE: the user wants it to end. text (or NULL) is shown now and then */
static BOOL step(const char *text, ULONG at, ULONG of)
{
    static ULONG last, shown;
    ULONG t = ticks(), m;
    UWORD code;
    if (t - last < 5 && t >= last)
        return !broken;
    last = t;
    while ((m = RA_HandleInput(win, &code)) != WMHI_LASTMSG)
        if ((m & WMHI_CLASSMASK) == WMHI_CLOSEWINDOW)
            broken = leaving = TRUE;
        else if (((m & WMHI_CLASSMASK) == WMHI_GADGETUP && (m & WMHI_GADGETMASK) == G_STOP) ||
                 ((m & WMHI_CLASSMASK) == WMHI_RAWKEY && code == 0x45))
            broken = TRUE;
    if (SetSignal(0, 0) & SIGBREAKF_CTRL_C)
        broken = leaving = TRUE;
    if (text && (t - shown >= 15 || t < shown)) {
        shown = t;
        status(text);
        gauge(at, of);
    }
    return !broken;
}

static const int starters[] = { G_SCAN, G_SUP, G_SENTER, G_FREAD, G_FWRITE, G_NMAKE, G_DFIND, G_DMARK, G_DDEL, G_CCALC };

static void begin_work(void)
{
    int i;
    broken = FALSE;
    busy = TRUE;
    for (i = 0; i < (int)(sizeof(starters) / sizeof(starters[0])); i++)
        setp(starters[i], GA_Disabled, TRUE);
    setp(G_STOP, GA_Disabled, FALSE);
    gauge(0, 0);
}

static void end_work(const char *text)
{
    int i;
    busy = FALSE;
    for (i = 0; i < (int)(sizeof(starters) / sizeof(starters[0])); i++)
        setp(starters[i], GA_Disabled, FALSE);
    setp(G_STOP, GA_Disabled, TRUE);
    gauge(0, 0);
    status(text);
}

static char *keep(APTR p, const char *s)
{
    char *t = AllocPooled(p, strlen(s) + 1);
    if (t)
        strcpy(t, s);
    return t;
}

/* ------------------------------------------------------------------ */
/* Space                                                               */

typedef struct Dir {
    struct Dir *up, *sub, *next;
    ULONG hi, lo, files;
    BOOL  closed;                       /* it could not be read */
    char  name[1];
} Dir;

typedef struct {
    ULONG hi, lo, files;
    Dir  *dir;                          /* NULL: a file, or the rest */
    UWORD permille;
    char  name[110], size[16], part[12], count[12];
} Row;

static APTR spool;                      /* the tree */
static Dir *root, *cur;
static char rootpath[ZC_PATH];
static Row *rows;
static ULONG nrows, seen;
static struct List slist;

static void add64(ULONG *hi, ULONG *lo, ULONG h, ULONG l)
{
    *lo += l;
    *hi += h + (*lo < l);
}

static BOOL bigger(ULONG ah, ULONG al, ULONG bh, ULONG bl)
{
    return ah > bh || (ah == bh && al > bl);
}

/* a * 1000 / b, of 64 bits */
static ULONG permille(ULONG ah, ULONG al, ULONG bh, ULONG bl)
{
    while (bh || bl > 0x3FFFFF) {
        al = al >> 1 | ah << 31;
        ah >>= 1;
        bl = bl >> 1 | bh << 31;
        bh >>= 1;
    }
    return bl ? al * 1000 / bl : 0;
}

static Dir *new_dir(Dir *up, const char *name)
{
    Dir *d = AllocPooled(spool, sizeof(Dir) + strlen(name));
    if (d) {
        memset(d, 0, sizeof(*d));
        strcpy(d->name, name);
        d->up = up;
        if (up) {
            d->next = up->sub;
            up->sub = d;
        }
    }
    return d;
}

static BOOL is_link_type(LONG t)
{
    return t == ST_LINKDIR || t == ST_SOFTLINK || t == ST_LINKFILE;
}

/* everything in the drawer locked by l; links are not followed, they can make loops */
static BOOL walk(BPTR l, Dir *d)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BOOL ok = fib != NULL;
    if (ok && Examine(l, fib)) {
        while (ok && ExNext(l, fib)) {
            if (!(++seen & 63))
                snprintf(msg, sizeof(msg), "%lu files and drawers...", (unsigned long)seen);
            if (!step(msg, 0, 0))
                ok = FALSE;
            else if (is_link_type(fib->fib_DirEntryType))
                d->files++;
            else if (fib->fib_DirEntryType > 0) {
                BPTR old = CurrentDir(l), sub = Lock(fib->fib_FileName, SHARED_LOCK);
                Dir *n = new_dir(d, (char *)fib->fib_FileName);
                CurrentDir(old);
                if (!n)
                    ok = FALSE;
                else if (sub)
                    ok = walk(sub, n);
                else
                    n->closed = TRUE;
                if (sub)
                    UnLock(sub);
                if (n) {
                    add64(&d->hi, &d->lo, n->hi, n->lo);
                    d->files += n->files;
                }
            } else {
                add64(&d->hi, &d->lo, 0, fib->fib_Size);
                d->files++;
            }
        }
        if (ok && IoErr() != ERROR_NO_MORE_ENTRIES)
            d->closed = TRUE;
    } else
        d->closed = TRUE;
    if (fib)
        FreeDosObject(DOS_FIB, fib);
    return ok;
}

/* the path of a drawer of the tree */
static BOOL dir_path(Dir *d, char *out, ULONG len)
{
    if (!d->up) {
        if (strlen(rootpath) >= len)
            return FALSE;
        strcpy(out, rootpath);
        return TRUE;
    }
    return dir_path(d->up, out, len) && AddPart((STRPTR)out, (STRPTR)d->name, len);
}

static ULONG bar_draw(register struct Hook *h __asm("a0"), register struct Node *n __asm("a2"),
                      register struct LBDrawMsg *m __asm("a1"))
{
    struct RastPort *rp = m->lbdm_RastPort;
    WORD x = m->lbdm_Bounds.MinX, y = m->lbdm_Bounds.MinY, x2 = m->lbdm_Bounds.MaxX, y2 = m->lbdm_Bounds.MaxY, wd;
    Row *r = NULL;
    (void)h;
    if (m->lbdm_MethodID != LV_DRAW)
        return LBCB_UNKNOWN;
    GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&r, TAG_DONE);
    SetDrMd(rp, JAM1);
    SetAPen(rp, m->lbdm_DrawInfo->dri_Pens[BACKGROUNDPEN]);
    RectFill(rp, x, y, x2, y2);
    if (r && x2 - x > 8 && y2 - y > 3) {
        wd = (LONG)(x2 - x - 4) * r->permille / 1000;
        SetAPen(rp, m->lbdm_DrawInfo->dri_Pens[SHADOWPEN]);
        Move(rp, x + 1, y2 - 1); Draw(rp, x + 1, y + 1); Draw(rp, x2 - 1, y + 1);
        SetAPen(rp, m->lbdm_DrawInfo->dri_Pens[SHINEPEN]);
        Draw(rp, x2 - 1, y2 - 1); Draw(rp, x + 1, y2 - 1);
        if (wd > 0) {
            SetAPen(rp, m->lbdm_DrawInfo->dri_Pens[FILLPEN]);
            RectFill(rp, x + 2, y + 2, x + 1 + wd, y2 - 2);
        }
    }
    return LBCB_OK;
}
static struct Hook barhook = { { NULL, NULL }, (ULONG (*)())bar_draw, NULL, NULL };

static int row_cmp(const void *a, const void *b)
{
    const Row *x = a, *y = b;
    return bigger(y->hi, y->lo, x->hi, x->lo) ? 1 : bigger(x->hi, x->lo, y->hi, y->lo) ? -1 :
           Stricmp((STRPTR)x->name, (STRPTR)y->name);
}

#define MAXROWS 2000
/* the drawers of the tree and the files, which are read again, of cur */
static void show_dir(void)
{
    static char path[ZC_PATH];
    char size[16], one[16];
    ULONG n = 0, i, fh = 0, fl = 0, more = 0;
    struct FileInfoBlock *fib;
    BPTR l;
    Dir *d;
    setp(G_SLIST, LISTBROWSER_Labels, ~0UL);
    FreeListBrowserList(&slist);
    NewList(&slist);
    nrows = 0;
    if (rows)
        FreeVec(rows);
    rows = NULL;
    if (cur && dir_path(cur, path, sizeof(path)) && (fib = AllocDosObject(DOS_FIB, NULL))) {
        for (d = cur->sub; d; d = d->next) n++;
        if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
            if (Examine(l, fib))
                while (ExNext(l, fib)) n++;
        }
        if ((rows = AllocVec((n + 1) * sizeof(Row), MEMF_CLEAR))) {
            for (d = cur->sub; d && nrows < n; d = d->next) {
                Row *r = &rows[nrows++];
                r->dir = d;
                r->hi = d->hi; r->lo = d->lo; r->files = d->files;
                strncpy(r->name, d->name, sizeof(r->name) - 1);
            }
            if (l && Examine(l, fib))
                while (nrows < n && ExNext(l, fib))
                    if (fib->fib_DirEntryType < 0 && !is_link_type(fib->fib_DirEntryType)) {
                        Row *r = &rows[nrows++];
                        r->lo = fib->fib_Size;
                        strncpy(r->name, (char *)fib->fib_FileName, sizeof(r->name) - 1);
                    }
            qsort(rows, nrows, sizeof(Row), row_cmp);
        }
        if (l)
            UnLock(l);
        FreeDosObject(DOS_FIB, fib);
    }
    for (i = 0; i < nrows; i++) {
        Row *r = &rows[i];
        struct Node *node;
        if (i >= MAXROWS) {
            add64(&fh, &fl, r->hi, r->lo);
            more++;
            continue;
        }
        r->permille = permille(r->hi, r->lo, cur->hi, cur->lo);
        if (r->permille > 1000)
            r->permille = 1000;         /* it has grown since */
        human(r->size, sizeof(r->size), r->hi, r->lo);
        snprintf(r->part, sizeof(r->part), "%d.%d%%", r->permille / 10, r->permille % 10);
        if (r->dir)
            snprintf(r->count, sizeof(r->count), "%lu", (unsigned long)r->files);
        if (r->dir && strlen(r->name) < sizeof(r->name) - 1)
            strcat(r->name, "/");
        if ((node = AllocListBrowserNode(5, LBNA_UserData, (ULONG)r,
                LBNA_Column, 0, LBNCA_Text, (ULONG)r->name,
                LBNA_Column, 1, LBNCA_Text, (ULONG)r->size, LBNCA_Justification, LCJ_RIGHT,
                LBNA_Column, 2, LBNCA_Text, (ULONG)r->part, LBNCA_Justification, LCJ_RIGHT,
                LBNA_Column, 3, LBNCA_RenderHook, (ULONG)&barhook, LBNCA_HookHeight, (w ? w->RPort->TxHeight : 8) + 2,
                LBNA_Column, 4, LBNCA_Text, (ULONG)r->count, LBNCA_Justification, LCJ_RIGHT, TAG_DONE)))
            AddTail(&slist, node);
    }
    SetPageGadgetAttrs(gad[G_SLIST], page, w, NULL, LISTBROWSER_Labels, (ULONG)&slist, LISTBROWSER_Selected, -1,
                       LISTBROWSER_Top, 0, TAG_DONE);
    if (cur) {
        human(size, sizeof(size), cur->hi, cur->lo);
        human(one, sizeof(one), fh, fl);
        n = snprintf(msg, sizeof(msg), "%s, %lu files: %.150s", size, (unsigned long)cur->files, path);
        if (cur->closed && n < sizeof(msg))
            n += snprintf(msg + n, sizeof(msg) - n, " (not all could be read)");
        if (more && n < sizeof(msg))
            snprintf(msg + n, sizeof(msg) - n, " (%lu small ones not shown: %s)", (unsigned long)more, one);
        status(msg);
    }
    setp(G_SUP, GA_Disabled, !cur || !cur->up);
}

static void do_scan(void)
{
    static char p[ZC_PATH];
    BPTR l;
    BOOL ok = FALSE;
    get_str(G_SPATH, p, sizeof(p));
    if (!full_path(p, rootpath, sizeof(rootpath)) || !is_dir(rootpath)) {
        request("Choose a disk or a drawer first.");
        return;
    }
    cur = root = NULL;
    show_dir();
    if (spool)
        DeletePool(spool);
    if (!(spool = CreatePool(MEMF_ANY, 16384, 8192)))
        return;
    begin_work();
    seen = 0;
    strcpy(msg, "Reading...");
    status(msg);
    if ((l = Lock((STRPTR)rootpath, SHARED_LOCK))) {
        if ((root = new_dir(NULL, "")))
            ok = walk(l, root);
        UnLock(l);
    }
    end_work("");
    cur = root;
    show_dir();
    if (!ok && root) {
        strncpy(p, msg, 150);
        p[150] = 0;
        snprintf(msg, sizeof(msg), "%s Only a part: %s", broken ? "Stopped." : "Not enough memory.", p);
        status(msg);
    }
}

static Row *picked(void)
{
    ULONG s = get(G_SLIST, LISTBROWSER_Selected);
    return s < nrows && s < MAXROWS ? &rows[s] : NULL;
}

static void enter(void)
{
    Row *r = picked();
    if (r && r->dir) {
        cur = r->dir;
        show_dir();
    }
}

/* ------------------------------------------------------------------ */
/* Floppy                                                              */

static struct List drives;
static char drivename[4][6];
static UBYTE driveno[4];
static int ndrives;

static void find_drives(void)
{
    struct MsgPort *mp = CreateMsgPort();
    struct IOExtTD *io = mp ? (struct IOExtTD *)CreateIORequest(mp, sizeof(*io)) : NULL;
    int u;
    NewList(&drives);
    for (u = 0; io && u < 4; u++)
        if (!OpenDevice((STRPTR)TD_NAME, u, (struct IORequest *)io, 0)) {
            struct Node *n;
            CloseDevice((struct IORequest *)io);
            snprintf(drivename[ndrives], 6, "DF%d:", u);
            driveno[ndrives] = u;
            if ((n = AllocChooserNode(CNA_Text, (ULONG)drivename[ndrives], TAG_DONE))) {
                AddTail(&drives, n);
                ndrives++;
            }
        }
    if (io) DeleteIORequest((struct IORequest *)io);
    if (mp) DeleteMsgPort(mp);
}

typedef struct {
    struct MsgPort *mp;
    struct IOExtTD *io;
    BOOL open, quiet;
    char *name;
    struct DriveGeometry g;
    ULONG track, tracks;                /* bytes, number */
    UBYTE *buf, *check;
} Floppy;

static LONG td(Floppy *f, UWORD cmd, APTR data, ULONG len, ULONG at)
{
    f->io->iotd_Req.io_Command = cmd;
    f->io->iotd_Req.io_Data = data;
    f->io->iotd_Req.io_Length = len;
    f->io->iotd_Req.io_Offset = at;
    f->io->iotd_Req.io_Flags = 0;
    return DoIO((struct IORequest *)f->io);
}

static const char *td_text(LONG e)
{
    switch (e) {
    case TDERR_WriteProt:    return "the disk is write protected";
    case TDERR_DiskChanged:  return "there is no disk in the drive";
    case TDERR_NoMem:        return "not enough memory";
    case TDERR_DriveInUse:   return "another program uses the drive";
    case TDERR_NoSecHdr: case TDERR_BadSecPreamble: case TDERR_BadSecID: case TDERR_BadHdrSum:
    case TDERR_BadSecSum: case TDERR_TooFewSecs: case TDERR_BadSecHdr: case TDERR_SeekError:
        return "the disk cannot be read there";
    }
    return "the drive gives an error";
}

static void floppy_close(Floppy *f)
{
    if (f->open) {
        td(f, TD_MOTOR, NULL, 0, 0);
        CloseDevice((struct IORequest *)f->io);
    }
    if (f->quiet)
        Inhibit((STRPTR)f->name, DOSFALSE);     /* DOS looks at the disk again */
    if (f->io) DeleteIORequest((struct IORequest *)f->io);
    if (f->mp) DeleteMsgPort(f->mp);
    if (f->buf) FreeVec(f->buf);
    if (f->check) FreeVec(f->check);
}

/* NULL: it is ready, else why not */
static const char *floppy_open(Floppy *f, BOOL write)
{
    ULONG d = get(G_FDRIVE, CHOOSER_Selected);
    LONG e;
    memset(f, 0, sizeof(*f));
    if (d >= (ULONG)ndrives)
        return "There is no floppy drive.";
    f->name = drivename[d];
    if (!(f->mp = CreateMsgPort()) || !(f->io = (struct IOExtTD *)CreateIORequest(f->mp, sizeof(*f->io))))
        return "Not enough memory.";
    if (OpenDevice((STRPTR)TD_NAME, driveno[d], (struct IORequest *)f->io, 0))
        return "The drive cannot be opened.";
    f->open = TRUE;
    if (td(f, TD_CHANGESTATE, NULL, 0, 0) || f->io->iotd_Req.io_Actual)
        return "There is no disk in the drive.";
    if (write && (td(f, TD_PROTSTATUS, NULL, 0, 0) || f->io->iotd_Req.io_Actual))
        return "The disk is write protected.";
    if ((e = td(f, TD_GETGEOMETRY, &f->g, sizeof(f->g), 0)))
        return "The drive does not tell the kind of the disk.";
    f->track = f->g.dg_SectorSize * f->g.dg_TrackSectors;
    f->tracks = f->g.dg_Cylinders * f->g.dg_Heads;
    if (!f->track || !f->tracks || !(f->buf = AllocVec(f->track, MEMF_PUBLIC)) ||
        !(f->check = AllocVec(f->track, MEMF_PUBLIC)))
        return "Not enough memory.";
    if (!(f->quiet = Inhibit((STRPTR)f->name, DOSTRUE) != 0))
        return "A program still uses this disk. Close it and try again.";
    return NULL;
}

static void adf_name(char *p, ULONG len)
{
    get_str(G_FPATH, p, len);
}

/* the ADF file to be written; asks for a name, or if it may take the place of one. FALSE: no */
static BOOL new_file(char *p, ULONG len, const char *title)
{
    BPTR l;
    adf_name(p, len);
    if (!p[0] || is_dir(p)) {
        if (!p[0])
            strcpy(p, "RAM:");
        AddPart((STRPTR)p, (STRPTR)"Disk.adf", len);
        if (!pick_path(p, len, title, FALSE, TRUE))
            return FALSE;
        if (is_dir(p)) {
            request("This is a drawer: give the file a name.");
            return FALSE;
        }
        setp(G_FPATH, STRINGA_TextVal, (ULONG)p);
    }
    if ((l = Lock((STRPTR)p, SHARED_LOCK))) {
        UnLock(l);
        snprintf(msg, sizeof(msg), "%.180s\nis there already.", p);
        return ask(msg, "Replace It|Cancel");
    }
    return TRUE;
}

/* an empty disk in a file */
static void do_new(void)
{
    static char p[ZC_PATH], name[40];
    static UBYTE b[22 * ADF_BLOCK];
    struct DateStamp d;
    unsigned long date[3];
    ULONG blocks = get(G_NSIZE, CHOOSER_Selected) ? ADF_HD : ADF_DD, at = 0;
    int ffs = get(G_NKIND, CHOOSER_Selected) == 0, i;
    BPTR out;
    BOOL ok = TRUE;
    get_str(G_NNAME, name, sizeof(name));
    if (!adf_name_ok(name)) {
        request("The name of a disk has 1 to 30 characters,\nwithout : and / in it.");
        return;
    }
    if (!new_file(p, sizeof(p), "Save the empty disk as"))
        return;
    DateStamp(&d);
    date[0] = d.ds_Days; date[1] = d.ds_Minute; date[2] = d.ds_Tick;
    begin_work();
    if (!(out = Open((STRPTR)p, MODE_NEWFILE))) {
        end_work("No file was made.");
        request("The file cannot be written there.");
        return;
    }
    while (ok && at < blocks && step("Making an empty disk...", at, blocks)) {
        for (i = 0; i < 22; i++)
            adf_block(b + i * ADF_BLOCK, at + i, blocks, ffs, name, date);
        ok = Write(out, b, sizeof(b)) == sizeof(b);
        at += 22;
    }
    if (!Close(out))
        ok = FALSE;
    if (!ok || at < blocks) {
        DeleteFile((STRPTR)p);
        end_work(ok ? "Stopped; no file was made." : "No file was made.");
        if (!ok)
            request("The file could not be written: is the disk it goes to full?");
        return;
    }
    snprintf(msg, sizeof(msg), "Done: an empty disk is in %.180s", p);
    end_work(msg);
}

static void do_read(void)
{
    static char p[ZC_PATH];
    Floppy f;
    const char *why;
    ULONG t, bad = 0;
    LONG e = 0;
    BPTR out = 0;
    BOOL ok = FALSE;
    if (!new_file(p, sizeof(p), "Save the disk as"))
        return;
    begin_work();
    status("Looking at the disk...");
    if ((why = floppy_open(&f, FALSE)))
        ;
    else if (!(out = Open((STRPTR)p, MODE_NEWFILE)))
        why = "The file cannot be written there.";
    else {
        for (t = 0; t < f.tracks; t++) {
            snprintf(msg, sizeof(msg), "Reading track %lu of %lu%s", (unsigned long)t + 1, (unsigned long)f.tracks,
                     bad ? ", there were errors" : "");
            if (!step(msg, t, f.tracks))
                break;
            if ((e = td(&f, CMD_READ, f.buf, f.track, t * f.track)) && (e = td(&f, CMD_READ, f.buf, f.track, t * f.track))) {
                ULONG s;
                if (e == TDERR_DiskChanged)
                    break;
                for (s = 0; s < f.g.dg_TrackSectors; s++) {     /* what can be saved of it */
                    UBYTE *at = f.buf + s * f.g.dg_SectorSize;
                    int go;
                    for (go = 0; go < 3; go++)
                        if (!(e = td(&f, CMD_READ, at, f.g.dg_SectorSize, t * f.track + s * f.g.dg_SectorSize)))
                            break;
                    if (e) {
                        memset(at, 0, f.g.dg_SectorSize);
                        bad++;
                    }
                }
                e = 0;
            }
            if (Write(out, f.buf, f.track) != (LONG)f.track) {
                why = "The file could not be written: is the disk it goes to full?";
                break;
            }
        }
        ok = t == f.tracks;
        if (!Close(out) && ok) {
            ok = FALSE;
            why = "The file could not be written: is the disk it goes to full?";
        }
        if (!ok)
            DeleteFile((STRPTR)p);
        if (!ok && e && !why)
            why = td_text(e);
    }
    floppy_close(&f);
    if (ok && bad) {
        snprintf(msg, sizeof(msg), "%lu sectors could not be read.\nThey are empty in the file.", (unsigned long)bad);
        end_work("The disk was read, with errors.");
        request(msg);
    } else if (ok) {
        snprintf(msg, sizeof(msg), "Done, all of the disk is in %.180s", p);
        end_work(msg);
    } else {
        end_work(broken ? "Stopped; no file was made." : "The disk was not read.");
        if (!broken && why)
            request(why);
    }
}

static void do_write(void)
{
    static char p[ZC_PATH], why2[120];
    struct FileInfoBlock *fib;
    Floppy f;
    const char *why = NULL;
    BOOL verify = get(G_FVERIFY, GA_Selected) != 0, ok = FALSE;
    ULONG size = 0, t = 0;
    LONG e = 0;
    BPTR in;
    adf_name(p, sizeof(p));
    if ((!p[0] || is_dir(p)) && !pick_path(p, sizeof(p), "Choose an ADF file", FALSE, FALSE))
        return;
    setp(G_FPATH, STRINGA_TextVal, (ULONG)p);
    if (!(in = Open((STRPTR)p, MODE_OLDFILE))) {
        request("This file cannot be opened.");
        return;
    }
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (ExamineFH(in, fib))
            size = fib->fib_Size;
        FreeDosObject(DOS_FIB, fib);
    }
    if (size != 901120 && size != 1802240) {
        Close(in);
        request("This is not an ADF file of a whole disk:\nit must have 901120 bytes, or 1802240 (HD).");
        return;
    }
    snprintf(msg, sizeof(msg), "Everything on the disk in %s will be lost.\nWrite %.150s to it?",
             ndrives ? drivename[get(G_FDRIVE, CHOOSER_Selected)] : "the drive", (char *)FilePart((STRPTR)p));
    if (!ask(msg, "Write|Cancel")) {
        Close(in);
        return;
    }
    begin_work();
    status("Looking at the disk...");
    if ((why = floppy_open(&f, TRUE)))
        ;
    else if (f.track * f.tracks != size)
        why = size > 901120 ? "This file is of an HD disk; the one in the drive is not." :
              "This file is of a normal (DD) disk; the one in the drive is not.";
    else {
        for (t = 0; t < f.tracks; t++) {
            int go;
            snprintf(msg, sizeof(msg), "Writing%s track %lu of %lu", verify ? " and checking" : "", (unsigned long)t + 1, (unsigned long)f.tracks);
            if (!step(msg, t, f.tracks))
                break;
            if (Read(in, f.buf, f.track) != (LONG)f.track) {
                why = "The file could not be read.";
                break;
            }
            for (go = 0; go < 3; go++) {
                if ((e = td(&f, TD_FORMAT, f.buf, f.track, t * f.track)))
                    continue;
                if (!verify)
                    break;
                td(&f, CMD_CLEAR, NULL, 0, 0);          /* not what the drive remembers */
                if (!(e = td(&f, CMD_READ, f.check, f.track, t * f.track)) && !memcmp(f.buf, f.check, f.track))
                    break;
                if (!e)
                    e = -1;
            }
            if (e) {
                snprintf(why2, sizeof(why2), "Track %lu: %s.\nThis disk is bad, or the drive.", (unsigned long)t + 1,
                         e == -1 ? "it reads back something else" : td_text(e));
                why = why2;
                break;
            }
        }
        ok = t == f.tracks;
    }
    Close(in);
    floppy_close(&f);
    if (ok)
        end_work(verify ? "Done: the disk was written and is the same as the file." : "Done: the disk was written.");
    else {
        end_work(broken ? "Stopped: only a part of the disk was written, it cannot be used." : "The disk was not written.");
        if (!broken && why)
            request(why);
    }
}

/* ------------------------------------------------------------------ */
/* Duplicates                                                          */

typedef struct {
    char *path;
    ULONG size;
    ULONG group;                        /* 0: alone */
    BOOL  gone;
} File;

static APTR dpool;
static File *files;
static ULONG nfiles, maxfiles, ngroups;
static File **shown;                    /* the rows of the list */
static ULONG nshown;
static struct List dlist;
static char duproot[ZC_PATH];

static BOOL add_file(const char *path, ULONG size)
{
    if (nfiles == maxfiles) {
        ULONG m = maxfiles ? maxfiles * 2 : 1024;
        File *n = AllocVec(m * sizeof(File), MEMF_ANY);
        if (!n)
            return FALSE;
        if (files) {
            CopyMem(files, n, nfiles * sizeof(File));
            FreeVec(files);
        }
        files = n;
        maxfiles = m;
    }
    memset(&files[nfiles], 0, sizeof(File));
    files[nfiles].size = size;
    return (files[nfiles++].path = keep(dpool, path)) != NULL;
}

static BOOL gather(char *path)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    ULONG n = strlen(path);
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    BOOL ok = fib != NULL;
    if (ok && l && Examine(l, fib))
        while (ok && ExNext(l, fib)) {
            ULONG k = strlen((char *)fib->fib_FileName);
            if (!(++seen & 63))
                snprintf(msg, sizeof(msg), "Looking for files: %lu...", (unsigned long)seen);
            if (!step(msg, 0, 0))
                ok = FALSE;
            else if (is_link_type(fib->fib_DirEntryType) || !AddPart((STRPTR)path, fib->fib_FileName, ZC_PATH))
                ;
            else if (fib->fib_DirEntryType > 0)
                ok = gather(path);
            else if (fib->fib_Size > 0 && (k < 5 || Stricmp(fib->fib_FileName + k - 5, (STRPTR)".info")))
                ok = add_file(path, fib->fib_Size);     /* (icons are alike on purpose) */
            path[n] = 0;
        }
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    return ok;
}

static int size_cmp(const void *a, const void *b)
{
    const File *x = a, *y = b;
    return x->size < y->size ? 1 : x->size > y->size ? -1 : strcmp(x->path, y->path);
}

#define CHUNK 32768
static UBYTE *b1, *b2;

/* 1: the same contents, 0: not, -1: one cannot be read, or Stop */
static int same_files(const char *x, const char *y, const char *text, ULONG at, ULONG of)
{
    BPTR f = Open((STRPTR)x, MODE_OLDFILE), g = Open((STRPTR)y, MODE_OLDFILE);
    ULONG part = 1024;                  /* most that differ do so early */
    int r = f && g ? 1 : -1;
    while (r == 1) {
        LONG n = Read(f, b1, part), k = Read(g, b2, part);
        if (n < 0 || k < 0 || !step(text, at, of))
            r = -1;
        else if (n != k || memcmp(b1, b2, n))
            r = 0;
        else if (n < (LONG)part)
            break;
        part = CHUNK;
    }
    if (f) Close(f);
    if (g) Close(g);
    return r;
}

static void dup_rows(void)
{
    static char size[16];
    ULONG i, wh = 0, wl = 0, copies = 0, last = 0;
    char *sizes;
    setp(G_DLIST, LISTBROWSER_Labels, ~0UL);
    FreeListBrowserList(&dlist);
    NewList(&dlist);
    nshown = 0;
    if (shown)
        FreeVec(shown);
    shown = NULL;
    for (i = 0; i < nfiles; i++)
        if (files[i].group && !files[i].gone)
            nshown++;
    if (nshown && (shown = AllocVec(nshown * sizeof(File *), MEMF_ANY))) {
        ULONG k = 0;
        for (i = 0; i < nfiles; i++)
            if (files[i].group && !files[i].gone)
                shown[k++] = &files[i];
        last = 0;
        for (i = 0; i < nshown; i++) {
            struct Node *node;
            File *f = shown[i];
            const char *dir = f->path + strlen(duproot);
            BOOL first = f->group != last;
            last = f->group;
            if (!first) {
                add64(&wh, &wl, 0, f->size);
                copies++;
            }
            if (*dir == '/') dir++;
            if (!(sizes = AllocPooled(dpool, 16)))
                break;
            human(sizes, 16, 0, f->size);
            if ((node = AllocListBrowserNode(3, LBNA_CheckBox, TRUE, LBNA_Checked, FALSE, LBNA_UserData, (ULONG)f,
                    LBNA_Column, 0, LBNCA_Text, (ULONG)(first ? sizes : "   the same"),
                    LBNA_Column, 1, LBNCA_Text, (ULONG)FilePart((STRPTR)f->path),
                    LBNA_Column, 2, LBNCA_Text, (ULONG)dir, TAG_DONE)))
                AddTail(&dlist, node);
        }
    }
    SetPageGadgetAttrs(gad[G_DLIST], page, w, NULL, LISTBROWSER_Labels, (ULONG)&dlist, LISTBROWSER_Selected, -1,
                       LISTBROWSER_Top, 0, TAG_DONE);
    human(size, sizeof(size), wh, wl);
    if (copies)
        snprintf(msg, sizeof(msg), "%lu copies of other files, %s.", (unsigned long)copies, size);
    else
        strcpy(msg, "No two files are the same.");
}

/* in the order of the groups, the biggest files first */
static int group_cmp(const void *a, const void *b)
{
    const File *x = a, *y = b;
    if (x->group != y->group)
        return !x->group ? 1 : !y->group ? -1 : x->group > y->group ? 1 : -1;
    return strcmp(x->path, y->path);
}

static void do_find(void)
{
    static char p[ZC_PATH];
    ULONG i, j, k, unread = 0;
    BOOL ok;
    get_str(G_DPATH, p, sizeof(p));
    if (!full_path(p, duproot, sizeof(duproot)) || !is_dir(duproot)) {
        request("Choose a disk or a drawer first.");
        return;
    }
    nfiles = ngroups = seen = 0;
    dup_rows();
    if (dpool)
        DeletePool(dpool);
    if (!(dpool = CreatePool(MEMF_ANY, 16384, 8192)))
        return;
    begin_work();
    strcpy(msg, "Looking for files...");
    strcpy(p, duproot);
    ok = gather(p);
    if (ok) {
        qsort(files, nfiles, sizeof(File), size_cmp);
        for (i = 0; i < nfiles && !broken; i = j) {
            for (j = i + 1; j < nfiles && files[j].size == files[i].size; j++) ;
            for (k = i; k < j && !broken; k++) {
                ULONG m;
                if (files[k].group || files[k].gone)
                    continue;
                for (m = k + 1; m < j && !broken; m++) {
                    int s;
                    if (files[m].group || files[m].gone)
                        continue;
                    snprintf(msg, sizeof(msg), "Comparing: %.180s", (char *)FilePart((STRPTR)files[m].path));
                    s = same_files(files[k].path, files[m].path, msg, i, nfiles);
                    if (s == 1) {
                        if (!files[k].group)
                            files[k].group = ++ngroups;
                        files[m].group = files[k].group;
                    } else if (s < 0 && !broken) {      /* which of them is it? */
                        BPTR f = Open((STRPTR)files[k].path, MODE_OLDFILE);
                        BOOL can = f && Read(f, b1, 1) == 1;
                        if (f) Close(f);
                        unread++;
                        if (!can) {
                            files[k].gone = TRUE;
                            break;
                        }
                        files[m].gone = TRUE;
                    }
                }
            }
        }
        qsort(files, nfiles, sizeof(File), group_cmp);
    }
    end_work("");
    dup_rows();
    if (broken || !ok) {
        strcpy(p, msg);
        snprintf(msg, sizeof(msg), "%s %.180s", broken ? "Stopped. So far:" : "Not enough memory. So far:", p);
    } else if (unread) {
        i = strlen(msg);
        snprintf(msg + i, sizeof(msg) - i, " %lu files could not be read.", (unsigned long)unread);
    }
    status(msg);
}

static BOOL checked(struct Node *n)
{
    ULONG c = 0;
    GetListBrowserNodeAttrs(n, LBNA_Checked, (ULONG)&c, TAG_DONE);
    return c != 0;
}

/* all but the first of each group, or none */
static void do_mark(void)
{
    struct Node *n;
    BOOL any = FALSE;
    ULONG last = 0;
    for (n = dlist.lh_Head; n->ln_Succ; n = n->ln_Succ)
        if (checked(n))
            any = TRUE;
    setp(G_DLIST, LISTBROWSER_Labels, ~0UL);
    for (n = dlist.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        File *f = NULL;
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&f, TAG_DONE);
        SetListBrowserNodeAttrs(n, LBNA_Checked, !any && f && f->group == last, TAG_DONE);
        if (f)
            last = f->group;
    }
    setp(G_DLIST, LISTBROWSER_Labels, (ULONG)&dlist);
}

/* into the Trashcan of its disk (C:zdel) */
static BOOL to_trash(const char *path)
{
    static char cmd[ZC_PATH + 24], q[ZC_PATH + 8];
    BPTR nil = Open((STRPTR)"NIL:", MODE_NEWFILE), l;
    LONG rc = 20;
    quoted(q, sizeof(q), path);
    snprintf(cmd, sizeof(cmd), "C:zdel %s QUIET", q);
    if (nil) {
        rc = SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, (ULONG)nil, NP_Error, (ULONG)nil, NP_CloseError, FALSE, TAG_DONE);
        Close(nil);
    }
    if (rc)
        return FALSE;
    if ((l = Lock((STRPTR)path, SHARED_LOCK)))
        UnLock(l);
    return !l;
}

static void do_delete(void)
{
    struct Node *n;
    ULONG i, marked = 0, done = 0, kept = 0;
    BOOL forever = FALSE, stop = FALSE;
    File *f;
    for (n = dlist.lh_Head; n->ln_Succ; n = n->ln_Succ)
        marked += checked(n);
    if (!marked) {
        request("Mark the files that may go first.\nMark Copies marks all but one of each.");
        return;
    }
    snprintf(msg, sizeof(msg), "Move %lu marked files to the Trashcan?\nOne of each stays in any case.\nPrograms may need a file at its place:\nbe careful with SYS:.", (unsigned long)marked);
    if (!ask(msg, "Move|Cancel"))
        return;
    begin_work();
    for (n = dlist.lh_Head; n->ln_Succ && !stop && !broken; n = n->ln_Succ) {
        File *stay = NULL;
        struct Node *o;
        f = NULL;
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&f, TAG_DONE);
        if (!f || !checked(n))
            continue;
        /* the one that stays: not marked if possible; still there, and still the same */
        for (o = dlist.lh_Head; o->ln_Succ; o = o->ln_Succ) {
            File *g = NULL;
            GetListBrowserNodeAttrs(o, LBNA_UserData, (ULONG)&g, TAG_DONE);
            if (g && g != f && g->group == f->group && !g->gone && (!stay || !checked(o)))
                stay = g;
        }
        snprintf(msg, sizeof(msg), "Checking and moving: %.180s", (char *)FilePart((STRPTR)f->path));
        if (!stay || same_files(stay->path, f->path, msg, done, marked) != 1) {
            kept++;
            continue;
        }
        if (!forever && to_trash(f->path))
            f->gone = TRUE;
        else {
            if (!forever) {
                LONG a = easy("Delete Them|Skip It|Stop", "This file did not go to a Trashcan\n(its disk may have none).\nDelete the files for ever?");
                if (a == 1) forever = TRUE;
                else if (a == 0) { stop = TRUE; break; }
                else { kept++; continue; }
            }
            f->gone = DeleteFile((STRPTR)f->path) != 0;
        }
        if (f->gone) done++;
        else kept++;
    }
    end_work("");
    /* a group of one is none */
    for (i = 0; i < nfiles; i++)
        if (files[i].group && !files[i].gone) {
            ULONG j, c = 0;
            for (j = i; j > 0 && files[j - 1].group == files[i].group; j--) ;
            for (; j < nfiles && files[j].group == files[i].group; j++) c += !files[j].gone;
            if (c < 2)
                files[i].gone = TRUE;   /* (not from the disk) */
        }
    dup_rows();
    i = strlen(msg);
    snprintf(msg + i, sizeof(msg) - i, " %lu files moved%s", (unsigned long)done, kept ? "" : ".");
    i = strlen(msg);
    if (kept)
        snprintf(msg + i, sizeof(msg) - i, ", %lu stayed.", (unsigned long)kept);
    status(msg);
}

/* ------------------------------------------------------------------ */
/* the checksum of a file                                              */

static const char *kinds[] = { "SHA-256", "SHA-1", "MD5", "CRC-32", NULL };
static char sum[72];

static void do_sum(void)
{
    static char p[ZC_PATH], want[200], w2[72];
    struct FileInfoBlock *fib;
    static Hash h;
    ULONG size = 0, at = 0, k = 0, i;
    int kind;
    LONG n = 0;
    BPTR f;
    get_str(G_CFILE, p, sizeof(p));
    if ((!p[0] || is_dir(p)) && !pick_path(p, sizeof(p), "Choose a file", FALSE, FALSE))
        return;
    setp(G_CFILE, STRINGA_TextVal, (ULONG)p);
    /* what it should be: its digits alone (a line of a .sha256 file has the name after them) */
    get_str(G_CWANT, want, sizeof(want));
    for (i = 0; want[i] == ' '; i++) ;
    for (; k < 64; i++) {
        char c = ToLower(want[i]);
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            break;
        w2[k++] = c;
    }
    w2[k] = 0;
    kind = k == 64 ? 0 : k == 40 ? 1 : k == 32 ? 2 : k == 8 ? 3 : -1;
    if (kind >= 0)
        setp(G_CKIND, CHOOSER_Selected, kind);
    else {
        kind = get(G_CKIND, CHOOSER_Selected);
        if (want[0]) {
            request("What it should be has not the length of any checksum:\n64 digits (SHA-256), 40 (SHA-1), 32 (MD5) or 8 (CRC-32).");
            return;
        }
    }
    if (!(f = Open((STRPTR)p, MODE_OLDFILE))) {
        request("This file cannot be opened.");
        return;
    }
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (ExamineFH(f, fib))
            size = fib->fib_Size;
        FreeDosObject(DOS_FIB, fib);
    }
    begin_work();
    setp(G_CSUM, GA_Text, (ULONG)"");
    hash_begin(&h, kind);
    snprintf(msg, sizeof(msg), "Reading %.200s", (char *)FilePart((STRPTR)p));
    while (step(msg, at, size) && (n = Read(f, b1, CHUNK)) > 0) {
        hash_add(&h, b1, n);
        at += n;
    }
    Close(f);
    if (broken || n < 0) {
        end_work(broken ? "Stopped." : "The file could not be read.");
        return;
    }
    hash_end(&h, sum);
    setp(G_CSUM, GA_Text, (ULONG)sum);
    end_work(!k ? "This is its checksum." : strcmp(sum, w2) ? "NOT the same: the file is damaged, or another one." : "The same: the file is right.");
    if (k && strcmp(sum, w2))
        DisplayBeep(w->WScreen);
}

/* ------------------------------------------------------------------ */

static struct HintInfo hints[] = {
    { G_SPATH, -1, (STRPTR)"The disk or drawer to look at", 0 },
    { G_SLIST, -1, (STRPTR)"The biggest first. A double-click goes into a drawer", 0 },
    { G_SUP, -1, (STRPTR)"Back to the drawer this one is in", 0 },
    { G_SSHOW, -1, (STRPTR)"Opens this drawer in a file manager window", 0 },
    { G_FPATH, -1, (STRPTR)"The ADF file: a whole floppy disk in one file", 0 },
    { G_FVERIFY, -1, (STRPTR)"Reads every track again after it is written", 0 },
    { G_FREAD, -1, (STRPTR)"Reads the disk in the drive and makes the ADF file", 0 },
    { G_FWRITE, -1, (STRPTR)"Writes the ADF file to the disk; what is on it is lost", 0 },
    { G_NNAME, -1, (STRPTR)"The name the empty disk has on the desktop", 0 },
    { G_NKIND, -1, (STRPTR)"FFS has more room; OFS is for an Amiga with Kickstart 1.3", 0 },
    { G_NMAKE, -1, (STRPTR)"Makes the ADF file named above: an empty, formatted disk", 0 },
    { G_DLIST, -1, (STRPTR)"Files with the same contents, one group after the other", 0 },
    { G_DMARK, -1, (STRPTR)"Marks all but one of each group, or unmarks all", 0 },
    { G_CWANT, -1, (STRPTR)"The checksum from the page of the download, to compare", 0 },
    { -1, -1, NULL, 0 }
};

static struct ColumnInfo scols[] = { { 38, (STRPTR)"Name", 0 }, { 14, (STRPTR)"Size", 0 }, { 11, (STRPTR)"Part", 0 },
                                     { 25, (STRPTR)"", 0 }, { 12, (STRPTR)"Files", 0 }, { -1, NULL, 0 } };
static struct ColumnInfo dcols[] = { { 24, (STRPTR)"Size", 0 }, { 32, (STRPTR)"Name", 0 }, { 44, (STRPTR)"Where", 0 }, { -1, NULL, 0 } };

#define BUTTON(id, text) gad[id] = ButtonObject, GA_ID, id, GA_RelVerify, TRUE, GA_Text, (ULONG)text, End
#define FIELD(id, val) gad[id] = StringObject, GA_ID, id, GA_RelVerify, TRUE, GA_TabCycle, TRUE, \
                           STRINGA_MaxChars, ZC_PATH, STRINGA_TextVal, (ULONG)val, End

static BOOL open_window(struct Screen *scr, int tab, const char *path)
{
    static struct List tabs, kindl, sizel, fsl;
    static const char *sizes[] = { "880 KB (DD)", "1.76 MB (HD)" }, *fss[] = { "FFS", "OFS" };
    static const char *names[] = { "Space", "Floppy (ADF)", "Duplicates and Checksum" };
    Object *p1, *p2, *p3;
    int i;
    NewList(&tabs);
    NewList(&kindl);
    NewList(&sizel);
    NewList(&fsl);
    for (i = 0; i < 2; i++) {
        struct Node *n = AllocChooserNode(CNA_Text, (ULONG)sizes[i], TAG_DONE);
        if (n) AddTail(&sizel, n);
        if ((n = AllocChooserNode(CNA_Text, (ULONG)fss[i], TAG_DONE))) AddTail(&fsl, n);
    }
    for (i = 0; i < 3; i++) {
        struct Node *n = AllocClickTabNode(TNA_Text, (ULONG)names[i], TNA_Number, i, TAG_DONE);
        if (n) AddTail(&tabs, n);
    }
    for (i = 0; kinds[i]; i++) {
        struct Node *n = AllocChooserNode(CNA_Text, (ULONG)kinds[i], TAG_DONE);
        if (n) AddTail(&kindl, n);
    }
    p1 = VLayoutObject, LAYOUT_SpaceOuter, TRUE,
        LAYOUT_AddChild, HLayoutObject,
            LAYOUT_AddChild, FIELD(G_SPATH, tab == 0 && path[0] ? path : "SYS:"),
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Look at", LabelEnd,
            LAYOUT_AddChild, BUTTON(G_SPICK, "..."), CHILD_WeightedWidth, 0,
            LAYOUT_AddChild, BUTTON(G_SCAN, "S_can"), CHILD_WeightedWidth, 0,
        LayoutEnd, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, gad[G_SLIST] = ListBrowserObject, GA_ID, G_SLIST, GA_RelVerify, TRUE,
            LISTBROWSER_Labels, (ULONG)&slist, LISTBROWSER_ColumnInfo, (ULONG)scols, LISTBROWSER_ColumnTitles, TRUE,
            LISTBROWSER_ShowSelected, TRUE, LISTBROWSER_Separators, FALSE,
        ListBrowserEnd, CHILD_MinWidth, 420, CHILD_MinHeight, 90,
        LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, BUTTON(G_SUP, "_Parent"),
            LAYOUT_AddChild, BUTTON(G_SENTER, "_Go In"),
            LAYOUT_AddChild, BUTTON(G_SSHOW, "_Open Drawer"),
        LayoutEnd, CHILD_WeightedHeight, 0,
    LayoutEnd;
    p2 = VLayoutObject, LAYOUT_SpaceOuter, TRUE,
        LAYOUT_AddChild, gad[G_FDRIVE] = ChooserObject, GA_ID, G_FDRIVE, GA_RelVerify, TRUE,
            CHOOSER_PopUp, TRUE, CHOOSER_Labels, (ULONG)&drives, GA_Disabled, !ndrives, ChooserEnd,
        CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Drive", LabelEnd, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, HLayoutObject,
            LAYOUT_AddChild, FIELD(G_FPATH, tab == 1 ? path : ""),
            LAYOUT_AddChild, BUTTON(G_FPICK, "..."), CHILD_WeightedWidth, 0,
        LayoutEnd, CHILD_Label, LabelObject, LABEL_Text, (ULONG)"ADF file", LabelEnd, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, gad[G_FVERIFY] = CheckBoxObject, GA_ID, G_FVERIFY, GA_RelVerify, TRUE, GA_Selected, TRUE,
            GA_Text, (ULONG)"_Check the disk while writing", End, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, BUTTON(G_FREAD, "_Read Disk to ADF"),
            LAYOUT_AddChild, BUTTON(G_FWRITE, "_Write ADF to Disk..."),
        LayoutEnd, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, VLayoutObject, LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_Label, (ULONG)"New empty disk, in the ADF file above",
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_AddChild, gad[G_NNAME] = StringObject, GA_ID, G_NNAME, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                STRINGA_MaxChars, 31, STRINGA_TextVal, (ULONG)"Empty", End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Name", LabelEnd,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, gad[G_NSIZE] = ChooserObject, GA_ID, G_NSIZE, GA_RelVerify, TRUE,
                    CHOOSER_PopUp, TRUE, CHOOSER_Labels, (ULONG)&sizel, ChooserEnd,
                LAYOUT_AddChild, gad[G_NKIND] = ChooserObject, GA_ID, G_NKIND, GA_RelVerify, TRUE,
                    CHOOSER_PopUp, TRUE, CHOOSER_Labels, (ULONG)&fsl, ChooserEnd,
                LAYOUT_AddChild, BUTTON(G_NMAKE, "_Make Empty ADF"),
            LayoutEnd, CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Size", LabelEnd,
        LayoutEnd, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, VLayoutObject, LayoutEnd,
    LayoutEnd;
    p3 = VLayoutObject, LAYOUT_SpaceOuter, TRUE,
        LAYOUT_AddChild, HLayoutObject,
            LAYOUT_AddChild, FIELD(G_DPATH, tab == 2 ? path : ""),
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Look in", LabelEnd,
            LAYOUT_AddChild, BUTTON(G_DPICK, "..."), CHILD_WeightedWidth, 0,
            LAYOUT_AddChild, BUTTON(G_DFIND, "_Find"), CHILD_WeightedWidth, 0,
        LayoutEnd, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, gad[G_DLIST] = ListBrowserObject, GA_ID, G_DLIST, GA_RelVerify, TRUE,
            LISTBROWSER_Labels, (ULONG)&dlist, LISTBROWSER_ColumnInfo, (ULONG)dcols, LISTBROWSER_ColumnTitles, TRUE,
            LISTBROWSER_ShowSelected, TRUE,
        ListBrowserEnd, CHILD_MinHeight, 70,
        LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, BUTTON(G_DMARK, "_Mark Copies"),
            LAYOUT_AddChild, BUTTON(G_DSHOW, "_Open Drawer"),
            LAYOUT_AddChild, BUTTON(G_DDEL, "_Delete Marked..."),
        LayoutEnd, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, VLayoutObject, LAYOUT_BevelStyle, BVS_GROUP, LAYOUT_Label, (ULONG)"Checksum of a file",
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, FIELD(G_CFILE, ""),
                LAYOUT_AddChild, BUTTON(G_CPICK, "..."), CHILD_WeightedWidth, 0,
                LAYOUT_AddChild, gad[G_CKIND] = ChooserObject, GA_ID, G_CKIND, GA_RelVerify, TRUE,
                    CHOOSER_PopUp, TRUE, CHOOSER_Labels, (ULONG)&kindl, ChooserEnd, CHILD_WeightedWidth, 0,
                LAYOUT_AddChild, BUTTON(G_CCALC, "Chec_k"), CHILD_WeightedWidth, 0,
            LayoutEnd, CHILD_Label, LabelObject, LABEL_Text, (ULONG)"File", LabelEnd,
            LAYOUT_AddChild, FIELD(G_CWANT, ""),
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Should be", LabelEnd,
            LAYOUT_AddChild, gad[G_CSUM] = ButtonObject, GA_ID, G_CSUM, GA_ReadOnly, TRUE,
                BUTTON_Justification, BCJ_LEFT, GA_Text, (ULONG)"", End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"It is", LabelEnd,
        LayoutEnd, CHILD_WeightedHeight, 0,
    LayoutEnd;
    page = PageObject, PAGE_Add, p1, PAGE_Add, p2, PAGE_Add, p3, PAGE_Current, tab, PageEnd;
    win = WindowObject,
        WA_Title, (ULONG)"ZorroDisk", WA_PubScreen, (ULONG)scr,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE, WA_Activate, TRUE,
        WA_Width, scr->Width < 700 ? scr->Width : 660, WA_Height, scr->Height < 400 ? scr->Height - scr->BarHeight - 1 : 400,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERSCREEN, WINDOW_GadgetHelp, TRUE, WINDOW_HintInfo, (ULONG)hints,
        WINDOW_ParentGroup, VLayoutObject, LAYOUT_SpaceOuter, TRUE, LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, gad[G_TABS] = ClickTabObject, GA_ID, G_TABS, GA_RelVerify, TRUE,
                CLICKTAB_Labels, (ULONG)&tabs, CLICKTAB_Current, tab, CLICKTAB_PageGroup, (ULONG)page, ClickTabEnd,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, gad[G_GAUGE] = FuelGaugeObject, GA_ID, G_GAUGE, FUELGAUGE_Min, 0, FUELGAUGE_Max, 100,
                    FUELGAUGE_Level, 0, FUELGAUGE_Percent, FALSE, FUELGAUGE_Orientation, FGORIENT_HORIZ, End,
                LAYOUT_AddChild, BUTTON(G_STOP, "Stop"), CHILD_WeightedWidth, 0,
            LayoutEnd, CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gad[G_STATUS] = ButtonObject, GA_ID, G_STATUS, GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE,
                BUTTON_Justification, BCJ_LEFT, GA_Text, (ULONG)"", End, CHILD_WeightedHeight, 0,
        LayoutEnd,
    WindowEnd;
    if (!win || !(w = RA_OpenWindow(win)))
        return FALSE;
    setp(G_STOP, GA_Disabled, TRUE);
    setp(G_SUP, GA_Disabled, TRUE);
    return TRUE;
}

static void pick_into(int g, const char *title, BOOL drawer, BOOL save)
{
    static char p[ZC_PATH];
    get_str(g, p, sizeof(p));
    if (pick_path(p, sizeof(p), title, drawer, save))
        setp(g, STRINGA_TextVal, (ULONG)p);
}

int main(int argc, char **argv)
{
    static char path[ZC_PATH];
    struct Screen *scr;
    ULONG mask = 0;
    int tab = 0, rc = RETURN_FAIL, i;
    for (i = 1; i < argc; i++)
        if (!Stricmp((STRPTR)argv[i], (STRPTR)"SPACE")) tab = 0;
        else if (!Stricmp((STRPTR)argv[i], (STRPTR)"FLOPPY")) tab = 1;
        else if (!Stricmp((STRPTR)argv[i], (STRPTR)"DUPLICATES")) tab = 2;
        else if (!full_path(argv[i], path, sizeof(path))) path[0] = 0;
    if (!first_one())
        return RETURN_OK;
    NewList(&slist);
    NewList(&dlist);
    b1 = AllocVec(CHUNK, MEMF_ANY);
    b2 = AllocVec(CHUNK, MEMF_ANY);
    find_drives();
    if (b1 && b2 && (scr = LockPubScreen(NULL))) {
        if (open_window(scr, tab, path)) {
            rc = RETURN_OK;
            status(tab == 1 ? "Put a disk in, choose the file, then read or write." : "Choose a disk or a drawer.");
            GetAttr(WINDOW_SigMask, win, &mask);
            if (path[0] && tab == 0)
                do_scan();
        }
        while (!rc && !leaving) {
            ULONG m, sig = Wait(mask | SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F);
            UWORD code;
            if (sig & SIGBREAKF_CTRL_C)
                break;
            if (sig & SIGBREAKF_CTRL_F) {
                WindowToFront(w);
                ActivateWindow(w);
            }
            while (!leaving && (m = RA_HandleInput(win, &code)) != WMHI_LASTMSG)
                switch (m & WMHI_CLASSMASK) {
                case WMHI_CLOSEWINDOW: leaving = TRUE; break;
                case WMHI_RAWKEY: if (code == 0x45) leaving = TRUE; break;
                case WMHI_GADGETUP:
                    switch (m & WMHI_GADGETMASK) {
                    case G_SPICK: pick_into(G_SPATH, "Choose a disk or a drawer", TRUE, FALSE); break;
                    case G_SCAN:  do_scan(); break;
                    case G_SUP:   if (cur && cur->up) { cur = cur->up; show_dir(); } break;
                    case G_SENTER: enter(); break;
                    case G_SLIST: if (get(G_SLIST, LISTBROWSER_RelEvent) & LBRE_DOUBLECLICK) enter(); break;
                    case G_SSHOW: {
                        Row *r = picked();
                        if (cur && dir_path(r && r->dir ? r->dir : cur, path, sizeof(path))) show_drawer(path);
                        break; }
                    case G_FPICK: pick_into(G_FPATH, "Choose an ADF file", FALSE, FALSE); break;
                    case G_FREAD: do_read(); break;
                    case G_FWRITE: do_write(); break;
                    case G_NMAKE: do_new(); break;
                    case G_DPICK: pick_into(G_DPATH, "Choose a disk or a drawer", TRUE, FALSE); break;
                    case G_DFIND: do_find(); break;
                    case G_DMARK: do_mark(); break;
                    case G_DDEL:  do_delete(); break;
                    case G_DSHOW: {
                        ULONG s = get(G_DLIST, LISTBROWSER_Selected);
                        if (shown && s < nshown) {
                            strncpy(path, shown[s]->path, sizeof(path) - 1);
                            *PathPart((STRPTR)path) = 0;
                            show_drawer(path);
                        }
                        break; }
                    case G_CPICK: pick_into(G_CFILE, "Choose a file", FALSE, FALSE); break;
                    case G_CCALC: do_sum(); break;
                    }
                }
        }
        if (win)
            DisposeObject(win);
        UnlockPubScreen(NULL, scr);
    }
    sf_cleanup();
    FreeListBrowserList(&slist);
    FreeListBrowserList(&dlist);
    if (rows) FreeVec(rows);
    if (shown) FreeVec(shown);
    if (files) FreeVec(files);
    if (spool) DeletePool(spool);
    if (dpool) DeletePool(dpool);
    if (b1) FreeVec(b1);
    if (b2) FreeVec(b2);
    drop_port();
    return rc;
}
