/* GetVisualInfo(), for gadtools.library 47.16 (AmigaOS 3.2) too: that one
 * looks for its tags where register A2 happens to point, not in the list it is
 * given. With leftovers in A2 it reads anywhere: wrong sizes, or it never
 * comes back. So: no tags, and nothing in A2 either. */
#ifndef VISINFO_H
#define VISINFO_H
#include <proto/gadtools.h>

static __inline__ APTR visual_info(struct Screen *scr)
{
    register APTR ret __asm("d0");
    register struct Screen *a0 __asm("a0") = scr;
    register APTR a1 __asm("a1") = NULL;
    register APTR a2 __asm("a2") = NULL;
    register struct Library *a6 __asm("a6") = (struct Library *)GadToolsBase;
    __asm volatile ("jsr a6@(-126:W)" : "=r"(ret), "+r"(a0), "+r"(a1)
                    : "r"(a2), "r"(a6) : "d1", "cc", "memory");
    return ret;
}
#endif
