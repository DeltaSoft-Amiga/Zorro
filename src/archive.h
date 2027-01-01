/* Zorro - archives as folders (xadmaster.library) */
#ifndef ZORRO_ARCHIVE_H
#define ZORRO_ARCHIVE_H

struct xadArchiveInfo;
struct xadFileInfo;

#include "unzip.h"

enum { ARC_FILES, ARC_DISK };

typedef struct ZArc {
    char  path[ZPATH_MAX];           /* the archive file */
    struct xadArchiveInfo *ai;
    int   kind;
    char  type[32];                  /* "LhA", "Zip", "FFS"... */
    BPTR  lha;                       /* the file, when it is read here and not by XAD */
    ZipDir zip;                      /* the directory of a .zip */
    BOOL  nozip;
    long  lhapos;                    /* the header of the next file there; -1: XAD does it */
} ZArc;

BOOL  arc_available(void);
void  arc_cleanup(void);
const char *arc_error(LONG err);
ZArc *arc_open(const char *path, LONG *err);
void  arc_close(ZArc *a);
struct xadFileInfo *arc_files(ZArc *a);
void  arc_date(struct xadFileInfo *fi, struct DateStamp *ds);
BOOL  arc_has_file(ZArc *a, const char *inner);
LONG  arc_list(ZArc *a, const char *inner, ZListing *l);
BOOL  arc_has_dir(ZArc *a, const char *inner);
LONG  arc_extract_entry(ZArc *a, struct xadFileInfo *fi, const char *out);
BOOL  arc_extract_temp(ZArc *a, const char *inner, char *out, ULONG len);
BOOL  arc_split(const char *vpath, char *arcpath, ULONG alen, char *inner, ULONG ilen);

/* for the preview: what is in it, as text. FALSE: cannot be read */
BOOL  arc_details(const char *path, ULONG size, char *out, ULONG len);

BOOL  arc_is_mountable(const char *name);
BOOL  arc_mount_image(const char *path, char *volpath, ULONG len);
void  arc_unmount_all(void);

#endif
