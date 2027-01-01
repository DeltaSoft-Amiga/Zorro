/* Zorro - file operations */
#ifndef ZORRO_FILEOPS_H
#define ZORRO_FILEOPS_H

enum { OP_COPY, OP_MOVE, OP_DELETE, OP_EXTRACT, OP_PACK, OP_SYNC, OP_UNDO };
enum { U_MOVE, U_TRASH, U_RENAME };
enum { POL_ASK, POL_REPLACE_ALL, POL_SKIP_ALL };
enum { PHASE_SCAN, PHASE_WORK };

typedef struct ZJob {
    struct ZJob *next;           /* while it waits */
    ULONG   id;                  /* a number of its own */
    int     op;
    char  **src;                 /* full paths */
    ULONG   nsrc;
    char    dest[ZPATH_MAX];     /* destination folder */
    char  **dsts;                /* OP_SYNC: each one's folder; NULL: delete it */
    BOOL    fromclip;
    struct Window *win;          /* for requesters */
    struct Task *task;           /* the worker, once it runs */
    /* worker state, read by the main task */
    volatile int   phase;
    volatile ULONG files_done, total_files;
    volatile ULONG bytes_done, total_bytes;
    char    current[ZNAME_MAX];
    volatile BOOL  abort, finished;
    BOOL    fresh;               /* the folder copied into was made just now: nothing is in it */
    int     policy;
    ULONG   left;                /* things skipped so far */
    volatile BOOL still;         /* it is paused, and stands still */
    volatile BOOL broken;        /* the connection to the server was lost: trying to get a new one */
    int     tries;               /* ... so many times, */
    ULONG   again;               /* ... and so many were made */
    ULONG   moved;               /* when something got through last (as due) */
    char    silent[128];         /* stopped while this server did not answer */
    BOOL    hangs;               /* this server hangs up instead of saying no */
    ULONG   best, bestf;         /* the bytes and files that were done when one broke last */
    ULONG   due;                 /* speed limit: when the next block may come (net_pace) */
    BOOL    kept;                /* OP_MOVE: some originals stay because of that */
    char    sbuf[ZPATH_MAX], dbuf[ZPATH_MAX];   /* the paths being worked on */
    struct ZArc *arc;            /* archive being read (worker side) */
    struct ZRemote *rem;         /* server connection (worker side) */
    int     ukind;               /* OP_MOVE, OP_UNDO: U_xxx */
    struct UPair *undo;          /* what was moved and can go back, the last one first */
    ULONG   nundo;               /* ... so many things (an icon with its file is one) */
    BOOL    unsure;              /* something was done that cannot be undone */
    LONG    rc;                  /* OP_PACK: return code of the packer */
    APTR    buf;
    ULONG   bufsize;
} ZJob;

extern ZJob *zjob;                                          /* the running one */
extern ZJob *zwaiting;                                      /* those after it */
extern BOOL  zhold;                                         /* paused */
extern int   zheld;                                         /* why: 0 by the user, 1 the last one was stopped, 2 it left something out */

BOOL  fileops_init(void);
ULONG fileops_sigmask(void);
void  fileops_done(void);
void  fileops_cleanup(void);
void  fileops_abort(void);
BOOL  fileops_progress(char *buf, ULONG len);
void  fileops_info(char *buf, ULONG len);                  /* the same for scripts (ARexx: JOB INFO) */

ULONG fileops_percent(const ZJob *j);
ULONG fileops_count(void);                                  /* how many wait */
void  fileops_pause(BOOL on);
BOOL  fileops_remove(ULONG id);                             /* these two: one that waits, by its id */
BOOL  fileops_shift(ULONG id, BOOL up);
void  fileops_cancel_all(void);
void  fileops_text(const ZJob *j, char *buf, ULONG len);    /* "Copy 3 items to Work:Pictures" */
BOOL  fileops_may_quit(void);                               /* asks when there is something left to do */
/* opswin.c (Zorro.tools) */
void  operations_window(BOOL front);                        /* opens it; front: make it the active one */
ULONG operations_sigmask(void);
void  operations_input(void);
void  operations_tick(void);
void  operations_close(void);

void  clip_set(Pane *p, BOOL cut);
ULONG clip_count(void);
void  fileops_paste_to(const char *dest);
void  fileops_paste(Pane *p);
void  fileops_copy_to_other(Pane *p, BOOL move);
void  fileops_trash(Pane *p);                              /* Delete: to the Trashcan */
void  fileops_drop(Pane *p, const char *dest, BOOL move);   /* dragged into a folder */
char **fileops_selected(Pane *p, ULONG *n);                 /* free with fileops_free_paths */
void  fileops_free_paths(char **v, ULONG n);
void  fileops_delete(Pane *p);
void  fileops_rename(Pane *p);
BOOL  rename_window(Pane *p);                               /* rename.c: several at once */
BOOL  rename_batch(Pane *p, const char *tmpl, const char *find, const char *repl, LONG start);
void  fileops_undo(void);
const char *fileops_undo_text(void);                        /* "Undo Move"; NULL: nothing to undo */
void  undo_begin(void);                                     /* renames: begin, each one, end */
void  undo_add(const char *from, const char *to);
void  undo_end(BOOL ok, ULONG n);
void  fileops_mkdir(Pane *p);
void  fileops_extract(Pane *p);
void  fileops_compress(Pane *p);
void  fileops_leave_out(Pane *p);
void  fileops_delete_paths(const char **paths, ULONG n);
/* sync.c: copy src[i] into the folder dst[i], replacing what is there;
 * dst[i] NULL: delete src[i]. Takes the arrays (AllocVec) */
BOOL  fileops_sync(char **src, char **dst, ULONG n);
void  compare_window(void);
BOOL  compare_batch(int mode, BOOL sub, BOOL contents, BOOL run, char *result, ULONG len);
void  fileops_transfer(const char **paths, ULONG n, const char *dest, BOOL move);

#endif
