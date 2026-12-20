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
void  desktop_tick(void);
void  desktop_retheme(void);     /* the icon theme changed */       /* about once a second */

#endif
