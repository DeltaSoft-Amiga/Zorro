/* Zorro - desktop mode (desktop.c) */
#ifndef ZORRO_DESKTOP_H
#define ZORRO_DESKTOP_H

extern struct Window *zdesk;
BOOL  desktop_open(void);
void  desktop_close(void);
ULONG desktop_sigmask(void);
void  desktop_repaint(void);
BOOL  desktop_handle(void);     /* FALSE = the user closed the desktop */
void  desktop_update(void);     /* volumes or left-out icons changed */
void  desktop_apps_changed(void);
void  desktop_tick(void);       /* about once a second */
void  desktop_retheme(void);     /* the icon theme changed */
void  desktop_leave_out(const char **paths, ULONG n);
void  desktop_drop(const char **v, ULONG n, WORD sx, WORD sy, BOOL move, BOOL canmove);   /* put icons on the desktop */

BOOL  wallpaper_set(const char *path);      /* wallpaper.c */
BOOL  wallpaper_pick(struct Window *w);    /* the user chooses one */
#define WALL_DIR "SYS:Prefs/Presets/Backdrops"
int   wallpaper_window(char *path, ULONG size);    /* wallwin.c: 1 picked, 0 not, -1 no window */
void  wallpaper_reap(void);                /* waits for its processes: before the program ends */
void  desktop_format(const char *path);    /* SYS:System/Format on a volume */
BOOL  desktop_icon_at(WORD sx, WORD sy);  /* the desktop (not covered, not the screen bar) at sx,sy */
void  desktop_icon_menu(WORD sx, WORD sy); /* the menu for the icon there, or the desktop's */

#endif
