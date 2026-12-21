/* Zorro - desktop mode (desktop.c) */
#ifndef ZORRO_DESKTOP_H
#define ZORRO_DESKTOP_H

extern struct Window *zdesk;
BOOL  desktop_open(void);
void  desktop_close(void);
ULONG desktop_sigmask(void);
BOOL  desktop_handle(void);     /* FALSE = the user closed the desktop */
void  desktop_update(void);     /* volumes or left-out icons changed */
void  desktop_apps_changed(void);
void  desktop_tick(void);       /* about once a second */
void  desktop_retheme(void);     /* the icon theme changed */
void  desktop_leave_out(const char **paths, ULONG n);
void  desktop_drop(const char **v, ULONG n, WORD sx, WORD sy, BOOL move);   /* put icons on the desktop */

BOOL  desktop_icon_at(WORD sx, WORD sy);  /* a desktop icon at screen position sx,sy, not covered */
void  desktop_icon_menu(WORD sx, WORD sy); /* its right-click menu */

#endif
