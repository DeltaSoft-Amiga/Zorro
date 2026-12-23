/*
 * ZorroTheme - turns a Linux icon theme (KDE, GNOME, XFCE, Cinnamon...)
 * into a Zorro icon theme, on the Amiga itself. What tools/mkztheme.py
 * does on Linux, the same .ztheme file.
 */
#ifndef ZT_H
#define ZT_H

#include <exec/types.h>

/* a file of the theme: from a tar or zip archive, or a folder */
typedef struct Ent {
    struct Ent *next;           /* in its hash chain */
    struct Ent *all;            /* all of them */
    char *path;                 /* inside the archive or the folder, with / */
    char *link;                 /* a link: the path it points to */
    UBYTE *data;
    ULONG len;
    UBYTE want;                 /* its contents are needed */
    UBYTE seen;                 /* found in the archive (as file or link) */
    UBYTE hint;                 /* the target of a wanted link: kept when met in pass 1 */
} Ent;

Ent *ent_find(const char *path);
Ent *ent_add(const char *path);
Ent *ent_first(void);
void ent_want(const char *path);
const UBYTE *ent_data(const char *path, ULONG *len);
void ent_free_all(void);

BOOL src_open(const char *path, char *err, int elen);
void src_close(void);
BOOL src_scan(char *err, int elen);
BOOL src_list_dir(const char *dir);
BOOL src_fetch(char *err, int elen);
BOOL src_is_dir(void);

/* in ztheme.c */
BOOL zt_wanted(const char *path);
BOOL zt_poll(void);             /* FALSE: Stop was pressed */
void zt_progress(ULONG done, ULONG total);
void zt_status(const char *text);
extern char zt_passname[64];

/* image.c */
UBYTE *png_decode(const UBYTE *d, ULONG len, int *w, int *h);
UBYTE *svg_render(const UBYTE *d, ULONG len, int size);
UBYTE *fit(UBYTE *rgba, int w, int h, int size);
UBYTE *shrink(const UBYTE *rgba, int w, int h, int nw, int nh);
BOOL is_grey(const UBYTE *rgba, int n);
int to_indexed(const UBYTE *rgba, int w, int h, const UBYTE *matte, UBYTE *data, UBYTE *pal);

#endif
