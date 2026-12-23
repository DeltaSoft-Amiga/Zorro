/*
 * Zorro - virtual views
 *
 *   devices://   every mounted volume, like "Computer" on other desktops
 *   desktop://   the Workbench desktop: the volumes and the icons left
 *                out on them (the .backdrop file in each volume's root)
 */
#include "zorro.h"
#include "net.h"

#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <proto/icon.h>
#include <workbench/workbench.h>
#include <string.h>
#include <stdio.h>

#define MAX_VOLS 32

struct Vol {
    char name[32];
    struct DateStamp date;
};

int virt_kind(const char *path)
{
    if (!Strnicmp((STRPTR)path, (STRPTR)VIRT_SEARCH_PREFIX, strlen(VIRT_SEARCH_PREFIX)))
        return VIRT_SEARCH;
    if (!Stricmp((STRPTR)path, (STRPTR)VIRT_DEVICES_PATH) ||
        !Stricmp((STRPTR)path, (STRPTR)"devices:/") || !Stricmp((STRPTR)path, (STRPTR)"devices:"))
        return VIRT_DEVICES;
    if (!Stricmp((STRPTR)path, (STRPTR)VIRT_DESKTOP_PATH) ||
        !Stricmp((STRPTR)path, (STRPTR)"desktop:/") || !Stricmp((STRPTR)path, (STRPTR)"desktop:"))
        return VIRT_DESKTOP;
    return VIRT_NONE;
}

/* the names of the mounted volumes; no DOS I/O while the list is locked */
static int get_volumes(struct Vol *v, int max)
{
    struct DosList *dl;
    int n = 0;
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES)) && n < max) {
        UBYTE *b = (UBYTE *)BADDR(dl->dol_Name);
        int l;
        if (!dl->dol_Task || !b)
            continue;
        l = b[0] > 30 ? 30 : b[0];
        memcpy(v[n].name, b + 1, l);
        v[n].name[l] = 0;
        v[n].date = dl->dol_misc.dol_volume.dol_VolumeDate;
        n++;
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    return n;
}

static BOOL quiet_exists(const char *path)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (l) UnLock(l);
    return l != 0;
}

/* a volume entry: size column shows the capacity, comment the free space */
static void add_volume(ZListing *l, struct Vol *v)
{
    static struct InfoData id __attribute__((aligned(4)));
    char path[40], tmp[48], f[24], t[24];
    ZEntry *e;
    BPTR lock;

    snprintf(path, sizeof(path), "%s:", v->name);
    if (!(e = lst_new_entry(l, v->name, TRUE)))
        return;
    e->dtype = ST_ROOT;
    e->date = v->date;
    e->target = pool_strdup(l->pool, path);
    theme_volume_key(path);             /* looked up now, for the drawing */
    snprintf(tmp, sizeof(tmp), "%sDisk.info", path);
    if (quiet_exists(tmp))
        e->flags |= ZEF_HASINFO;
    if (!lst_finish_entry(l, e))
        return;
    e->kind = KIND_VOLUME;
    if ((lock = Lock((STRPTR)path, SHARED_LOCK))) {
        if (Info(lock, &id) && id.id_NumBlocks) {
            ULONG bpb = id.id_BytesPerBlock;
            ULONG fk = ((id.id_NumBlocks - id.id_NumBlocksUsed) / 4) * (bpb / 256);
            ULONG tk = (id.id_NumBlocks / 4) * (bpb / 256);
            if (fk < 0x400000UL) fmt_size(f, sizeof(f), fk * 1024);
            else snprintf(f, sizeof(f), "%u.%u GB", fk >> 20, ((fk >> 10) & 1023) * 10 >> 10);
            if (tk < 0x400000UL) fmt_size(t, sizeof(t), tk * 1024);
            else snprintf(t, sizeof(t), "%u.%u GB", tk >> 20, ((tk >> 10) & 1023) * 10 >> 10);
            e->sizetxt = pool_strdup(l->pool, t);
            snprintf(tmp, sizeof(tmp), "%s free", f);
            e->comment = pool_strdup(l->pool, tmp);
            e->size = tk;               /* KB, for sorting */
            if (!e->sizetxt) e->sizetxt = (STRPTR)"";
        }
        UnLock(lock);
    }
}

/* the icons left out on a volume */
static void add_leftouts(ZListing *l, const char *vol)
{
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    char bd[48], line[ZPATH_MAX], full[ZPATH_MAX];
    BPTR fh;

    snprintf(bd, sizeof(bd), "%s:.backdrop", vol);
    if (!(fh = Open((STRPTR)bd, MODE_OLDFILE)))
        return;
    while (FGets(fh, line, sizeof(line))) {
        LONG n = strlen(line);
        BPTR lk;
        ZEntry *e;
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = 0;
        if (!n)
            continue;
        /* ":Utilities/Clock" relative to the volume's root */
        snprintf(full, sizeof(full), "%s:%s", vol, line[0] == ':' ? line + 1 : line);
        if (!(lk = Lock((STRPTR)full, SHARED_LOCK))) {
            /* Workbench shows a left-out icon even when the object behind
             * it is gone: only the .info has to be there */
            char inf[ZPATH_MAX + 8];
            struct DiskObject *dob;
            snprintf(inf, sizeof(inf), "%s.info", full);
            if (quiet_exists(inf) && (dob = GetDiskObject((STRPTR)full))) {
                BOOL dir = dob->do_Type == WBDRAWER || dob->do_Type == WBGARBAGE;
                if ((e = lst_new_entry(l, path_file(full), dir))) {
                    e->dtype = dir ? ST_USERDIR : ST_FILE;
                    e->target = pool_strdup(l->pool, full);
                    e->flags |= ZEF_HASINFO;
                    lst_finish_entry(l, e);
                }
                FreeDiskObject(dob);
            }
            continue;
        }
        if (Examine(lk, &fib) && (e = lst_new_entry(l, path_file(full), fib.fib_DirEntryType > 0))) {
            e->dtype = fib.fib_DirEntryType;
            e->size = fib.fib_Size;
            e->date = fib.fib_Date;
            e->prot = fib.fib_Protection;
            e->target = pool_strdup(l->pool, full);
            e->flags |= ZEF_HASINFO;
            if (fib.fib_Comment[0])
                e->comment = pool_strdup(l->pool, fib.fib_Comment);
            lst_finish_entry(l, e);
        }
        UnLock(lk);
    }
    Close(fh);
}

LONG virt_list(int kind, ZListing *l)
{
    static struct Vol vols[MAX_VOLS];
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin = me->pr_WindowPtr;
    int n, i;

    if (!rem_listing_begin(l))
        return ERROR_NO_FREE_STORE;
    if (kind == VIRT_SEARCH)
        return 0;               /* search.c fills it */
    n = get_volumes(vols, MAX_VOLS);
    {
        /* the boot volume first, as on Workbench */
        char sys[40];
        BPTR lk = Lock((STRPTR)"SYS:", SHARED_LOCK);
        if (lk && NameFromLock(lk, sys, sizeof(sys))) {
            char *c = strchr(sys, ':');
            if (c) *c = 0;
            for (i = 1; i < n; i++)
                if (!Stricmp((STRPTR)vols[i].name, (STRPTR)sys)) {
                    struct Vol t = vols[i];
                    memmove(&vols[1], &vols[0], i * sizeof(vols[0]));
                    vols[0] = t;
                    break;
                }
        }
        if (lk) UnLock(lk);
    }
    me->pr_WindowPtr = (APTR)-1;        /* no "insert volume" requesters */
    /* each volume followed by the icons left out on it, as Workbench
     * lays them out */
    for (i = 0; i < n; i++) {
        add_volume(l, &vols[i]);
        if (kind == VIRT_DESKTOP)
            add_leftouts(l, vols[i].name);
    }
    me->pr_WindowPtr = oldwin;
    return 0;
}
