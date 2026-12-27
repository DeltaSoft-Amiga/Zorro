/*
 * Zorro - small helpers: formatting, strings, paths.
 */
#include <intuition/intuition.h>
#include <exec/memory.h>
#include <utility/date.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/wb.h>
#include <proto/utility.h>
#include <proto/timer.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"

/* ------------------------------------------------------------------ */

LONG xstrlcpy(char *d, const char *s, LONG n)
{
    LONG i = 0;
    if (n <= 0)
        return 0;
    while (i < n - 1 && s[i]) {
        d[i] = s[i];
        i++;
    }
    d[i] = 0;
    return i;
}

/* "512 B", "12.3 KB", "4.0 MB", "1.2 GB" */
/* a number in decimal (at least "wid" digits), without printf: these two
 * run for every file of a folder */
static char *put_num(char *s, ULONG n, int wid)
{
    char t[12];
    int i = 0;
    do {
        if (n < 65536) {                /* one DIVU.W, not a 32 bit division */
            UWORD v = n, q = v / 10;
            t[i++] = '0' + (v - q * 10);
            n = q;
        } else {
            ULONG q = n / 10;
            t[i++] = '0' + (n - q * 10);
            n = q;
        }
    } while (n);
    while (i < wid)
        t[i++] = '0';
    while (i)
        *s++ = t[--i];
    return s;
}

void fmt_size(char *buf, ULONG len, ULONG b)
{
    char t[24], *s;
    int sh = b < 1024UL ? 0 : b < 1024UL * 1024UL ? 10 : b < 1024UL * 1024UL * 1024UL ? 20 : 30;
    s = put_num(t, b >> sh, 1);
    if (sh) {
        *s++ = '.';
        *s++ = '0' + ((((b >> (sh - 10)) & 1023) * 10) >> 10);
    }
    *s++ = ' ';
    if (sh)
        *s++ = sh == 10 ? 'K' : sh == 20 ? 'M' : 'G';
    *s++ = 'B';
    *s = 0;
    xstrlcpy(buf, t, len);
}

/* "Today 14:03", "Yesterday 09:12", "2026-12-01 18:44" */
void fmt_date(char *buf, ULONG len, const struct DateStamp *ds)
{
    struct DateStamp now;
    char t[32], *s = t;
    UWORD min = (ULONG)ds->ds_Minute < 1440 ? ds->ds_Minute : 0;

    DateStamp(&now);
    if (ds->ds_Days == now.ds_Days) {
        strcpy(t, "Today ");
        s += 6;
    } else if (ds->ds_Days + 1 == now.ds_Days) {
        strcpy(t, "Yesterday ");
        s += 10;
    } else {
        struct ClockData cd;
        Amiga2Date((ULONG)ds->ds_Days * 86400UL, &cd);
        s = put_num(s, cd.year, 4);
        *s++ = '-';
        s = put_num(s, cd.month, 2);
        *s++ = '-';
        s = put_num(s, cd.mday, 2);
        *s++ = ' ';
    }
    s = put_num(s, min / 60, 2);
    *s++ = ':';
    s = put_num(s, min % 60, 2);
    *s = 0;
    xstrlcpy(buf, t, len);
}

/* ------------------------------------------------------------------ */
/* natural, case-insensitive compare (ISO-8859-1)                      */

static const UBYTE lower_tab[256] = {
#define R(x) x,x+1,x+2,x+3,x+4,x+5,x+6,x+7,x+8,x+9,x+10,x+11,x+12,x+13,x+14,x+15
    R(0x00), R(0x10), R(0x20), R(0x30),
    0x40, 'a','b','c','d','e','f','g','h','i','j','k','l','m','n','o',
    'p','q','r','s','t','u','v','w','x','y','z', 0x5B,0x5C,0x5D,0x5E,0x5F,
    R(0x60), R(0x70), R(0x80), R(0x90), R(0xA0), R(0xB0),
    0xE0,0xE1,0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xEB,0xEC,0xED,0xEE,0xEF,
    0xF0,0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xD7,0xF8,0xF9,0xFA,0xFB,0xFC,0xFD,0xFE,0xDF,
    R(0xE0), R(0xF0)
#undef R
};

#ifdef NO_ASM
int natcmp(const char *a, const char *b)
{
    const UBYTE *p = (const UBYTE *)a, *q = (const UBYTE *)b;

    for (;;) {
        UBYTE c = *p, d = *q;
        if (c == d && (c < '0' || c > '9')) {
            if (!c)
                return 0;
            p++; q++;
            continue;
        }
        if (c >= '0' && c <= '9' && d >= '0' && d <= '9') {
            /* compare whole numbers: skip zeros, longer run wins */
            const UBYTE *s1, *s2;
            LONG n1, n2;
            while (*p == '0') p++;
            while (*q == '0') q++;
            s1 = p; s2 = q;
            while (*p >= '0' && *p <= '9') p++;
            while (*q >= '0' && *q <= '9') q++;
            n1 = p - s1; n2 = q - s2;
            if (n1 != n2)
                return n1 < n2 ? -1 : 1;
            while (s1 < p) {
                if (*s1 != *s2)
                    return *s1 < *s2 ? -1 : 1;
                s1++; s2++;
            }
            continue;
        }
        c = lower_tab[c];
        d = lower_tab[d];
        if (c != d)
            return c < d ? -1 : 1;
        if (!c)
            return 0;
        p++; q++;
    }
}
#else
/* src/asm/natcmp.s uses the same table */
const UBYTE *zlower_tab = lower_tab;
#endif

/*
 * Libraries, devices, handlers and the like: program files by their looks,
 * but nothing to start. A handler or Roadshow's bsdsocket.library started
 * like a program takes the message of Workbench for something else, and
 * the Amiga goes down. With an icon somebody meant it to be opened.
 */
BOOL is_module(const char *path)
{
    static const char *const end[] = {
        ".library", ".device", ".class", ".datatype", ".gadget", ".image", ".resource",
        ".usbclass", "-handler", "filesystem", "/Shell-Seg", ":Shell-Seg",
        "/System-startup", ":System-startup",
        "/Zorro.sftp", ":Zorro.sftp", "/Zorro.smb", ":Zorro.smb", "/Zorro.text", ":Zorro.text", "/Zorro.tools", ":Zorro.tools"        /* ours */
    };
    char info[ZPATH_MAX];
    ULONG w = 0;
    BPTR f;
    int i;
    for (i = 0; !str_endsi(path, end[i]); )
        if (++i == sizeof(end) / sizeof(end[0]))
            return FALSE;
    snprintf(info, sizeof(info), "%s.info", path);
    if ((f = Lock((STRPTR)info, SHARED_LOCK))) {
        UnLock(f);
        return FALSE;
    }
    if ((f = Open((STRPTR)path, MODE_OLDFILE))) {
        if (Read(f, &w, 4) != 4)
            w = 0;
        Close(f);
    }
    return w == 0x3F3;
}

BOOL str_endsi(const char *s, const char *suffix)
{
    LONG ls = strlen(s), lx = strlen(suffix), i;
    if (lx > ls)
        return FALSE;
    s += ls - lx;
    for (i = 0; i < lx; i++)
        if (lower_tab[(UBYTE)s[i]] != lower_tab[(UBYTE)suffix[i]])
            return FALSE;
    return TRUE;
}

STRPTR pool_strdup(APTR pool, const char *s)
{
    LONG n = strlen(s) + 1;
    STRPTR d = AllocPooled(pool, n);
    if (d)
        CopyMem((APTR)s, d, n);
    return d;
}

/* ------------------------------------------------------------------ */
/* paths                                                               */

/* FALSE: it did not fit, and dst is not the path of name */
BOOL path_join(char *dst, ULONG len, const char *dir, const char *name)
{
    ULONG n = xstrlcpy(dst, dir, len), k = strlen(name);
    if (dir[n])
        return FALSE;
    if (n && dst[n - 1] != ':' && dst[n - 1] != '/' && n + 1 < len) {
        dst[n++] = '/';
        dst[n] = 0;
    }
    xstrlcpy(dst + n, name, len - n);
    return n + k < len;
}

const char *path_file(const char *path)
{
    const char *s = path, *last = path;
    for (; *s; s++)
        if (*s == ':' || *s == '/')
            last = s + 1;
    return last;
}

/* string based parent: "A:b/c" -> "A:b", "A:b" -> "A:", "A:" -> FALSE */
BOOL path_parent(char *path)
{
    LONG n = strlen(path);
    if (n == 0 || path[n - 1] == ':')
        return FALSE;
    if (path[n - 1] == '/')
        path[--n] = 0;
    while (n > 0 && path[n - 1] != '/' && path[n - 1] != ':')
        n--;
    if (n > 0 && path[n - 1] == '/')
        n--;
    path[n] = 0;
    return TRUE;
}

struct Device *TimerBase;       /* set by main.c from its timer request */

ULONG zmillis(void)
{
    struct timeval tv;
    if (!TimerBase)
        return zticks * 100;
    GetSysTime(&tv);
    return tv.tv_secs * 1000 + tv.tv_micro / 1000;
}

#ifdef ZDEBUG
#include <stdarg.h>
void zdbg(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    BPTR fh;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if ((fh = Open((STRPTR)"Work:zorro.debug", MODE_READWRITE))) {
        Seek(fh, 0, OFFSET_END);
        FPuts(fh, (STRPTR)buf);
        FPutC(fh, '\n');
        Close(fh);
    }
}
#endif

/* ------------------------------------------------------------------ */
/* menus that are made again while the program runs                     */

/* CreateMenus leaves NextSelect 0, which is not "no more" (MENUNULL) but
 * the first item of the first menu; Intuition only sets it when an item
 * is picked. A pick made in the old strip and looked up in a new one
 * would then go on to that first item, for ever. */
void menus_init(struct Menu *m)
{
    struct MenuItem *it, *sub;
    for (; m; m = m->NextMenu)
        for (it = m->FirstItem; it; it = it->NextItem) {
            it->NextSelect = MENUNULL;
            for (sub = it->SubItem; sub; sub = sub->NextItem)
                sub->NextSelect = MENUNULL;
        }
}

/* a pick waits in the window's port: it belongs to the strip it has now,
 * which must stay until the pick is handled (call after ClearMenuStrip) */
BOOL menus_picked(struct Window *w)
{
    struct Node *n;
    BOOL found = FALSE;
    Forbid();
    if (w->UserPort)
        for (n = w->UserPort->mp_MsgList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
            struct IntuiMessage *im = (struct IntuiMessage *)n;
            if (im->IDCMPWindow == w && im->Class == IDCMP_MENUPICK && im->Code != MENUNULL)
                found = TRUE;
        }
    Permit();
    return found;
}

/* ------------------------------------------------------------------ */
/* settings files                                                      */

static void new_name(const char *file, char *out, ULONG len)
{
    snprintf(out, len, "%s.new", file);
}

/* write a small file so that a crash, a full disk or a reset never leaves
 * half of it: into "<file>.new" first, which then takes the old one's
 * place. FALSE: the old file is as it was */
BOOL safe_write(const char *file, const char *data, LONG len)
{
    char tmp[ZPATH_MAX];
    BPTR fh;
    BOOL ok;
    int i;
    new_name(file, tmp, sizeof(tmp));
    if (!(fh = Open((STRPTR)tmp, MODE_NEWFILE)))
        return FALSE;
    ok = Write(fh, (APTR)data, len) == len;
    ok = Close(fh) && ok;
    if (!ok) {
        DeleteFile((STRPTR)tmp);
        return FALSE;
    }
    /* (somebody may just be reading it: a few tries) */
    for (i = 0; i < 10; i++) {
        if (!DeleteFile((STRPTR)file) && IoErr() != ERROR_OBJECT_NOT_FOUND) {
            Delay(5);
            continue;
        }
        if (Rename((STRPTR)tmp, (STRPTR)file))
            return TRUE;
    }
    if ((fh = Open((STRPTR)file, MODE_OLDFILE))) {
        Close(fh);                      /* the old one is still there */
        DeleteFile((STRPTR)tmp);
    }
    return FALSE;
}

/* the copy in ENV: is written in place. It is in memory, where nothing is
 * left after a reset anyway, and AmigaOS 3.2 brings a file that is missing
 * there back from ENVARC: at once, so it cannot be replaced by renaming */
BOOL plain_write(const char *file, const char *data, LONG len)
{
    BPTR fh = Open((STRPTR)file, MODE_NEWFILE);
    BOOL ok;
    if (!fh)
        return FALSE;
    ok = Write(fh, (APTR)data, len) == len;
    return Close(fh) && ok;
}

/* open such a file for reading; if the machine stopped between the two
 * steps above, the new one is complete and still has its other name */
BPTR safe_read(const char *file)
{
    char tmp[ZPATH_MAX];
    BPTR fh = Open((STRPTR)file, MODE_OLDFILE);
    if (!fh) {
        new_name(file, tmp, sizeof(tmp));
        if (Rename((STRPTR)tmp, (STRPTR)file))
            fh = Open((STRPTR)file, MODE_OLDFILE);
    }
    return fh;
}

/* OpenWorkbenchObject from the drawer of the object and with its bare name:
 * the new program gets that drawer as the current one (many look for their
 * files there; ours is where Zorro was started from, SYS:WBStartup), and its
 * WBArg is a name and not a whole path, as from Workbench */
BOOL wb_open(const char *path, struct TagItem *tags)
{
    const char *name = (const char *)FilePart((STRPTR)path);
    char up[ZPATH_MAX];
    BPTR dir = 0, old;
    BOOL ok;
    /* from the path: a game often has an icon only, and no file of its name */
    if (*name && name != path && strlen(path) < sizeof(up)) {
        strcpy(up, path);
        *PathPart((STRPTR)up) = 0;
        dir = Lock((STRPTR)up, SHARED_LOCK);
    }
    if (dir) {
        old = CurrentDir(dir);
        ok = OpenWorkbenchObjectA((STRPTR)name, tags) || OpenWorkbenchObjectA((STRPTR)path, tags);
        CurrentDir(old);
        UnLock(dir);
    } else
        ok = OpenWorkbenchObjectA((STRPTR)path, tags);
    return ok;
}

/* for programs that inherit the current drawer: SYS:, not where Zorro was
 * started from (SYS:WBStartup). cd_back() takes what cd_sys() gave */
BPTR cd_sys(void)
{
    BPTR l = Lock((STRPTR)"SYS:", SHARED_LOCK);
    return l ? CurrentDir(l) : (BPTR)-1;
}

void cd_back(BPTR old)
{
    if (old != (BPTR)-1)
        UnLock(CurrentDir(old));
}

/* the path of an icon with no file of its name: Workbench knows it by the
 * name without .info */
void lone_icon(char *path)
{
    LONG n = strlen(path);
    BPTR l;
    if (n < 6 || !str_endsi(path, ".info") || path[n - 6] == '/' || path[n - 6] == ':')
        return;
    path[n - 5] = 0;
    if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
        UnLock(l);
        path[n - 5] = '.';
    }
}
