/*
 * aclick X Y [RIGHT] [DOUBLE] [DOWN|UP|MOVE] [SHIFT] - test helper: move the pointer
 * to X,Y on the front screen and click, by sending events to input.device.
 * DOWN only presses the button, UP only lets it go, MOVE only moves (drags).
 * SHIFT: the events carry the left Shift qualifier.
 * WHEELUP/WHEELDOWN, MIDDLE, BACK/FORWARD: what a NewMouse driver sends
 * for the wheel, the middle button and the 4th/5th buttons.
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

static UWORD xqual;

static void button(UWORD code)
{
    struct InputEvent ie;
    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWMOUSE;
    ie.ie_Code = code;
    ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | xqual;
    send(&ie);
}

int main(void)
{
    LONG args[13] = {0};
    struct RDArgs *rd = ReadArgs((STRPTR)"X/A/N,Y/A/N,RIGHT/S,DOUBLE/S,DOWN/S,UP/S,MOVE/S,SHIFT/S,WHEELUP/S,WHEELDOWN/S,MIDDLE/S,BACK/S,FORWARD/S", args, NULL);
    struct MsgPort *port;
    struct InputEvent ie;
    struct IEPointerPixel pp;
    int n, k;

    if (!rd) { PrintFault(IoErr(), (STRPTR)"aclick"); return 10; }
    if (args[7])
        xqual = IEQUALIFIER_LSHIFT;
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
    if (args[6])        /* MOVE keeps the button held (menus stay open) */
        ie.ie_Qualifier = (args[2] ? IEQUALIFIER_RBUTTON : IEQUALIFIER_LEFTBUTTON) | xqual;
    send(&ie);
    Delay(5);
    if (args[8] || args[9] || args[11] || args[12]) {
        /* rawkeys 0x7A/0x7B (wheel), 0x7E/0x7F (buttons 4/5), down and up */
        UWORD k = args[8] ? 0x7A : args[9] ? 0x7B : args[11] ? 0x7E : 0x7F;
        struct InputEvent ke;
        memset(&ke, 0, sizeof(ke));
        ke.ie_Class = IECLASS_RAWKEY;
        ke.ie_Code = k;
        ke.ie_Qualifier = xqual;
        send(&ke);
        Delay(1);
        ke.ie_Code = k | IECODE_UP_PREFIX;
        send(&ke);
        n = 0;
        goto done;
    }
    if (args[10]) {
        button(IECODE_MBUTTON);
        Delay(2);
        button(IECODE_MBUTTON | IECODE_UP_PREFIX);
        goto done;
    }
    n = args[3] ? 2 : 1;
    if (args[6])
        n = 0;
    else if (args[4] || args[5]) {
        UWORD b = args[2] ? IECODE_RBUTTON : IECODE_LBUTTON;
        button(args[5] ? (b | IECODE_UP_PREFIX) : b);
        n = 0;
    }
    for (k = 0; k < n; k++) {
        UWORD b = args[2] ? IECODE_RBUTTON : IECODE_LBUTTON;
        button(b);
        Delay(2);
        button(b | IECODE_UP_PREFIX);
        Delay(3);
    }
done:
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    FreeArgs(rd);
    return 0;
}
