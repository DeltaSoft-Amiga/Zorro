/*
 * Zorro - dragging files out of a pane.
 *
 * The lists (flist.c) and the icon view (grid.c) end with the code
 * ZDRAG_CODE when a press turns into a drag. The window then follows it
 * (the button is still down, so its SELECTUP comes as IDCMP_MOUSEBUTTONS)
 * and gui.c drops the files where the button is let go. Here is only the
 * pointer it has meanwhile.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <intuition/pointerclass.h>
#include <devices/inputevent.h>
#include <graphics/gfx.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "zorro.h"

static Object *dragptr;
static struct BitMap *ptrbm;

/* ------------------------------------------------------------------ */
/* the pointer while dragging: an arrow with a sheet of paper          */

static const char *ptrart[16] = {
    "22..............",
    "212.............",
    "2112............",
    "21112...........",
    "211112..........",
    "2111112.........",
    "2112222222222...",
    "212.2333333332..",
    "22..2322222232..",
    "2...2333333332..",
    ".....2322222232.",
    ".....2333333332.",
    ".....2322222232.",
    ".....2333333332.",
    ".....2222222222.",
    "................",
};

static void make_pointer(void)
{
    int y, x;
    if (!(ptrbm = AllocBitMap(16, 16, 2, BMF_CLEAR, NULL)))
        return;
    for (y = 0; y < 16; y++) {
        UWORD p0 = 0, p1 = 0;
        for (x = 0; x < 16; x++) {
            int c = ptrart[y][x] == '.' ? 0 : ptrart[y][x] - '0';
            if (c & 1) p0 |= 0x8000 >> x;
            if (c & 2) p1 |= 0x8000 >> x;
        }
        ((UWORD *)ptrbm->Planes[0])[y * (ptrbm->BytesPerRow / 2)] = p0;
        ((UWORD *)ptrbm->Planes[1])[y * (ptrbm->BytesPerRow / 2)] = p1;
    }
    dragptr = NewObject(NULL, (STRPTR)POINTERCLASS,
                        POINTERA_BitMap, (ULONG)ptrbm,
                        POINTERA_WordWidth, 1,
                        POINTERA_XOffset, 0,
                        POINTERA_YOffset, 0,
                        TAG_DONE);
}

/* ------------------------------------------------------------------ */

void dnd_cleanup(void)
{
    if (dragptr)
        DisposeObject(dragptr);
    dragptr = NULL;
    if (ptrbm) {
        WaitBlit();
        FreeBitMap(ptrbm);
    }
    ptrbm = NULL;
}

Object *dnd_pointer(void)
{
    if (!ptrbm)
        make_pointer();
    return dragptr;
}
