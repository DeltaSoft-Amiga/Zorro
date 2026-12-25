/* Zorro - AppIcons, AppMenuItems and AppWindows (wbpatch.c) */
#ifndef ZORRO_WBPATCH_H
#define ZORRO_WBPATCH_H

#include <exec/nodes.h>
#include <workbench/workbench.h>

enum { ZAPP_ICON, ZAPP_MENU, ZAPP_WINDOW };

typedef struct ZApp {
    struct MinNode node;
    UBYTE  type;
    APTR   handle;              /* what workbench.library returned */
    ULONG  id, ud;
    struct MsgPort *port;
    struct DiskObject *dob;     /* AppIcon: the program's own image */
    struct Window *win;         /* AppWindow */
    char   text[64];
    char   key[4];              /* AppMenuItem command key */
    ULONG  getkey, usekey;      /* AppMenuItem sub-menu keys */
    ULONG  serial;              /* unique, never reused */
} ZApp;

BOOL  wbp_install(void);
void  wbp_remove(void);
void  wbp_adopt(struct Window *w);  /* look for what was made before */
void  wbp_adopt_tick(void);
void  wbp_adopt_end(void);
ULONG wbp_sigmask(void);
BOOL  wbp_handle(void);         /* TRUE: the lists changed */
void  wbp_lock(void);
void  wbp_unlock(void);
ZApp *wbp_first(void);
ZApp *wbp_next(ZApp *a);
ULONG wbp_appwindow(struct Window *w);
BOOL  wbp_send(ULONG serial, UWORD amclass, LONG nargs, const char **paths, WORD mx, WORD my);

#endif
