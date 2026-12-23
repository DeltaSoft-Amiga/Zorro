/* Zorro - right-click (context) menus */
#ifndef ZORRO_CTXMENU_H
#define ZORRO_CTXMENU_H

#include <exec/types.h>

#define CTX_MAX 48

enum {
    CTX_SEP       = 1,          /* a separator line */
    CTX_OFF       = 2,          /* shown but cannot be picked */
    CTX_CHECKED   = 4,          /* with a check mark */
    CTX_CHECKABLE = 8           /* may have one (leaves room for it) */
};

typedef struct CtxItem {
    const char *label;
    const char *key;            /* shortcut shown on the right, or NULL */
    ULONG cmd;                  /* returned when picked (not 0) */
    UBYTE flags;
    const struct CtxItem *sub;  /* a sub-menu, or NULL (cmd is not used) */
    int   nsub;
} CtxItem;

/* show a menu at screen position sx,sy; the right button may still be
 * held. Returns the picked item's cmd, 0 if none. parent is activated
 * again afterwards (unless the user clicked another window). */
struct Window;
ULONG ctxmenu_run(struct Window *parent, WORD sx, WORD sy, const CtxItem *items, int n);

#endif
