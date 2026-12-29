/* zwin - test helper: what every window tells about how it gets its keys (for ZorroClip) */
#include <exec/memory.h>
#include <exec/execbase.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/classes.h>
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <stdio.h>
#include <string.h>
#define OK(p) ((ULONG)(p) > 1024 && !((ULONG)(p) & 1) && TypeOfMem((APTR)(p)))
static char out[30000]; static int n;
/* (what amiga.lib's sprintf returns is not the length) */
#define add(...) (sprintf(out + n, __VA_ARGS__), n += strlen(out + n))
static void say(struct Window *w)
{
    struct Gadget *g; struct Requester *q; struct Menu *m; struct MenuItem *i, *s;
    add("%s|idcmp %08lx port %ld task %s", w->Title ? (char *)w->Title : "-", w->IDCMPFlags, (long)(w->UserPort != 0),
        w->UserPort && w->UserPort->mp_SigTask ? ((struct Task *)w->UserPort->mp_SigTask)->tc_Node.ln_Name : "-");
    if (OK(w->UserData)) {
        Class *c = OCLASS(w->UserData);
        add(" userdata");
        if (OK(c) && c->cl_ID && TypeOfMem((APTR)c->cl_ID)) add(" class %.30s", c->cl_ID);
    }
    for (g = w->FirstGadget; g; g = g->NextGadget) if (g->Activation & GACT_ACTIVEGADGET) add(" ACTIVE(type %lx flags %lx)", (long)g->GadgetType, (long)g->Flags);
    for (q = w->FirstRequest; q; q = q->OlderRequest) for (g = q->ReqGadget; g; g = g->NextGadget) if (g->Activation & GACT_ACTIVEGADGET) add(" REQACTIVE");
    add(" keys ");
    for (m = w->MenuStrip; m; m = m->NextMenu) for (i = m->FirstItem; i; i = i->NextItem) {
        if (i->Flags & COMMSEQ) out[n++] = i->Command;
        for (s = i->SubItem; s; s = s->NextItem) if (s->Flags & COMMSEQ) out[n++] = s->Command;
    }
    {
        struct Hook *h = w->WLayer ? w->WLayer->BackFill : NULL;
        struct Library *mui = (struct Library *)FindName(&SysBase->LibList, "muimaster.library");
        add(" flags %lx more %lx ext %lx backfill %lx", w->Flags, w->MoreFlags, (long)w->ExtData, (long)h);
        if (OK(h)) add(" entry %lx", (long)h->h_Entry);
        if (mui) add(" mui %lx open %lx", (long)mui, *(ULONG *)((char *)mui - 4));
        for (g = w->FirstGadget; g; g = g->NextGadget) add(" [%lx id %lx u %lx]", (long)g->GadgetType, (long)g->GadgetID, (long)g->UserData);
    }
    out[n++] = '\n'; out[n] = 0;
}
int main(void)
{
    struct Screen *s; struct Window *w;
    Forbid();
    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen) for (w = s->FirstWindow; w; w = w->NextWindow) if (n < 28000) say(w);
    Permit();
    fputs(out, stdout); return 0;
}
