/*
 * xadmaster.library calls for m68k gcc (bebbo inline macros).
 * Offsets from the official xadmaster_lib.fd (as in the Free Pascal
 * amunits binding): only the functions Zorro uses.
 */
#ifndef ZORRO_XAD_INLINE_H
#define ZORRO_XAD_INLINE_H

#include <inline/macros.h>
#include "xadmaster.h"

extern struct Library *xadMasterBase;
#define XAD_BASE_NAME xadMasterBase

#define xadAllocObjectA(type, tags) \
    LP2(0x1E, APTR, xadAllocObjectA, ULONG, type, d0, struct TagItem *, tags, a0, , XAD_BASE_NAME)
#define xadFreeObjectA(obj, tags) \
    LP2NR(0x24, xadFreeObjectA, APTR, obj, a0, struct TagItem *, tags, a1, , XAD_BASE_NAME)
#define xadGetInfoA(ai, tags) \
    LP2(0x30, LONG, xadGetInfoA, struct xadArchiveInfo *, ai, a0, struct TagItem *, tags, a1, , XAD_BASE_NAME)
#define xadFreeInfo(ai) \
    LP1NR(0x36, xadFreeInfo, struct xadArchiveInfo *, ai, a0, , XAD_BASE_NAME)
#define xadFileUnArcA(ai, tags) \
    LP2(0x3C, LONG, xadFileUnArcA, struct xadArchiveInfo *, ai, a0, struct TagItem *, tags, a1, , XAD_BASE_NAME)
#define xadGetErrorText(err) \
    LP1(0x48, STRPTR, xadGetErrorText, ULONG, err, d0, , XAD_BASE_NAME)
#define xadConvertDatesA(tags) \
    LP1(0x5A, LONG, xadConvertDatesA, struct TagItem *, tags, a0, , XAD_BASE_NAME)
#define xadGetDiskInfoA(ai, tags) \
    LP2(0x84, LONG, xadGetDiskInfoA, struct xadArchiveInfo *, ai, a0, struct TagItem *, tags, a1, , XAD_BASE_NAME)

/* varargs helpers */
#define XADTAGS(...) ((struct TagItem *)(ULONG[]){ __VA_ARGS__ })

#endif
