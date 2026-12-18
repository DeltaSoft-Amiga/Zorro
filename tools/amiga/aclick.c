/*
 * aclick X Y [RIGHT] [DOUBLE] - test helper: move the pointer to X,Y on the
 * front screen and click, by sending events to input.device.
 */
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <string.h>

static struct IOStdReq *io;

static void send(struct InputEvent *ie)
{
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = ie;
    io->io_Length = sizeof(*ie);
    DoIO((struct IORequest *)io);
}

static void button(UWORD code)
{
    struct InputEvent ie;
    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWMOUSE;
    ie.ie_Code = code;
    ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
    send(&ie);
}

int main(void)
{
    LONG args[4] = {0};
    struct RDArgs *rd = ReadArgs((STRPTR)"X/A/N,Y/A/N,RIGHT/S,DOUBLE/S", args, NULL);
    struct MsgPort *port;
    struct InputEvent ie;
    struct IEPointerPixel pp;
    int n, k;

    if (!rd) { PrintFault(IoErr(), (STRPTR)"aclick"); return 10; }
    port = CreateMsgPort();
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    if (!io || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) return 20;

    memset(&ie, 0, sizeof(ie));
    memset(&pp, 0, sizeof(pp));
    pp.iepp_Screen = IntuitionBase->FirstScreen;
    pp.iepp_Position.X = *(LONG *)args[0];
    pp.iepp_Position.Y = *(LONG *)args[1];
    ie.ie_Class = IECLASS_NEWPOINTERPOS;
    ie.ie_SubClass = IESUBCLASS_PIXEL;
    ie.ie_EventAddress = &pp;
    send(&ie);
    Delay(5);
    n = args[3] ? 2 : 1;
    for (k = 0; k < n; k++) {
        UWORD b = args[2] ? IECODE_RBUTTON : IECODE_LBUTTON;
        button(b);
        Delay(2);
        button(b | IECODE_UP_PREFIX);
        Delay(3);
    }
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    FreeArgs(rd);
    return 0;
}
