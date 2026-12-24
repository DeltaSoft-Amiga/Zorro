/*
 * zdu [DIR] [DEPTH n] [TREE]
 *
 * How much room a drawer takes, with everything in it: its drawers, the
 * biggest first (DEPTH 1, the default), or as a tree down to DEPTH levels
 * (TREE). No DIR: the Shell's current folder. Ctrl+C stops.
 */
#include <exec/memory.h>
#include <proto/utility.h>
#include "zcmd.h"

static const char ver[] __attribute__((used)) = "$VER: zdu 1.1 (24.12.2026)";

typedef struct {
    ULONG hi, lo;                       /* bytes, 64 bits */
    ULONG files, dirs;
} Sum;

typedef struct {
    char *name;
    int   depth;
    Sum   s;
} Node;

static Node *nodes;
static int   nnodes, maxnodes;
static int   maxdepth = 1;
static BOOL  broken;
static ULONG unreadable;

static void add(Sum *a, const Sum *b)
{
    ULONG lo = a->lo + b->lo;
    a->hi += b->hi + (lo < a->lo);
    a->lo = lo;
    a->files += b->files;
    a->dirs += b->dirs;
}

static int new_node(const char *name, int depth)
{
    Node *n;
    if (nnodes == maxnodes) {
        int m = maxnodes ? maxnodes * 2 : 64;
        Node *nn = AllocVec(m * sizeof(Node), MEMF_CLEAR);
        if (!nn)
            return -1;
        if (nodes) {
            memcpy(nn, nodes, nnodes * sizeof(Node));
            FreeVec(nodes);
        }
        nodes = nn;
        maxnodes = m;
    }
    n = &nodes[nnodes];
    if (!(n->name = AllocVec(strlen(name) + 1, MEMF_ANY)))
        return -1;
    strcpy(n->name, name);
    n->depth = depth;
    return nnodes++;
}

/* everything in the drawer locked by l; drawers down to maxdepth become
 * nodes (in the order they are met: a tree, parents first) */
static void walk(BPTR l, int depth, Sum *s)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    if (!fib)
        return;
    if (Examine(l, fib))
        while (!broken && ExNext(l, fib)) {
            if (ctrl_c()) {
                broken = TRUE;
                break;
            }
            /* links to drawers are not followed: they can make loops */
            if (fib->fib_DirEntryType == ST_LINKDIR || fib->fib_DirEntryType == ST_SOFTLINK) {
                Sum f = { 0, 0, 1, 0 };
                add(s, &f);
            } else if (fib->fib_DirEntryType > 0) {
                BPTR old = CurrentDir(l), sub = Lock(fib->fib_FileName, SHARED_LOCK);
                Sum in = { 0, 0, 0, 1 };
                int k = -1;
                CurrentDir(old);
                if (depth < maxdepth)
                    k = new_node((char *)fib->fib_FileName, depth + 1);
                if (sub) {
                    walk(sub, depth + 1, &in);
                    UnLock(sub);
                } else
                    unreadable++;
                if (k >= 0)
                    nodes[k].s = in;
                add(s, &in);
            } else {
                Sum f = { 0, fib->fib_Size, 1, 0 };
                add(s, &f);
            }
        }
    FreeDosObject(DOS_FIB, fib);
}

static void print(const char *name, int indent, Sum *s)
{
    static char line[200], size[24];
    human(size, sizeof(size), s->hi, s->lo);
    snprintf(line, sizeof(line), "%10s %7lu %*s%s\n", size, (unsigned long)s->files, indent * 2, "", name);
    FPuts(Output(), (STRPTR)line);
}

static BOOL bigger(Sum *a, Sum *b)
{
    return a->hi > b->hi || (a->hi == b->hi && a->lo > b->lo);
}

struct Library *UtilityBase;

int main(void)
{
    static char path[ZC_PATH], line[100];
    LONG args[3] = { 0, 0, 0 };
    struct RDArgs *rd = ReadArgs((STRPTR)"DIR,DEPTH/N/K,TREE/S", args, NULL);
    Sum total = { 0, 0, 0, 0 }, here = { 0, 0, 0, 0 };
    BPTR l;
    int i, j;

    if (!rd) {
        PrintFault(IoErr(), (STRPTR)"zdu");
        return RETURN_FAIL;
    }
    UtilityBase = OpenLibrary((STRPTR)"utility.library", 37);
    if (args[1])
        maxdepth = *(LONG *)args[1] < 1 ? 1 : *(LONG *)args[1] > 32 ? 32 : *(LONG *)args[1];
    if (!full_path(args[0] ? (char *)args[0] : "", path, sizeof(path)) || !is_dir(path)) {
        say_err("zdu", "not a drawer:", args[0] ? (char *)args[0] : "");
        FreeArgs(rd);
        return RETURN_ERROR;
    }
    if (!(l = Lock((STRPTR)path, SHARED_LOCK))) {
        PrintFault(IoErr(), (STRPTR)"zdu");
        FreeArgs(rd);
        return RETURN_ERROR;
    }
    walk(l, 0, &total);
    UnLock(l);

    FPuts(Output(), (STRPTR)"      Size   Files Drawer\n");
    if (args[2]) {
        /* the tree, in the order the drawers were met */
        for (i = 0; i < nnodes; i++)
            print(nodes[i].name, nodes[i].depth - 1, &nodes[i].s);
    } else {
        /* the drawers of one level, the biggest first */
        int *ix = AllocVec((nnodes + 1) * sizeof(int), MEMF_ANY);
        int m = 0;
        if (ix) {
            for (i = 0; i < nnodes; i++)
                if (nodes[i].depth == 1) {
                    for (j = m; j > 0 && bigger(&nodes[i].s, &nodes[ix[j - 1]].s); j--)
                        ix[j] = ix[j - 1];
                    ix[j] = i;
                    m++;
                }
            for (i = 0; i < m; i++)
                print(nodes[ix[i]].name, 0, &nodes[ix[i]].s);
            FreeVec(ix);
        }
    }
    /* the files right in the drawer */
    here = total;
    for (i = 0; i < nnodes; i++)
        if (nodes[i].depth == 1) {
            ULONG lo = here.lo - nodes[i].s.lo;
            here.hi -= nodes[i].s.hi + (lo > here.lo);
            here.lo = lo;
            here.files -= nodes[i].s.files;
        }
    if (here.files)
        print("(files here)", 0, &here);
    print(path, 0, &total);
    snprintf(line, sizeof(line), "%lu files in %lu drawers%s\n", (unsigned long)total.files,
             (unsigned long)total.dirs, broken ? " - stopped, so far" : "");
    FPuts(Output(), (STRPTR)line);
    if (unreadable) {
        snprintf(line, sizeof(line), "%lu drawers could not be read", (unsigned long)unreadable);
        say_err("zdu", line, NULL);
    }
    for (i = 0; i < nnodes; i++)
        FreeVec(nodes[i].name);
    if (nodes)
        FreeVec(nodes);
    if (UtilityBase)
        CloseLibrary(UtilityBase);
    FreeArgs(rd);
    return broken ? RETURN_WARN : unreadable ? RETURN_WARN : RETURN_OK;
}
