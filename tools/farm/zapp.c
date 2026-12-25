/* zapp NAME [CHURN] - puts an AppIcon, two Tools items (one in a sub-menu) and an AppWindow on Workbench, and writes every
 * AppMessage to Work:NAME.log; ends with Ctrl+C. CHURN: makes and removes them again and again, as fast as it goes */
#include <workbench/workbench.h>
#include <workbench/startup.h>
#include <intuition/intuition.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/intuition.h>
#include <proto/wb.h>
#include <stdio.h>
#include <string.h>
struct Library *WorkbenchBase, *IconBase; struct IntuitionBase *IntuitionBase;
static struct MsgPort *mp;
static FILE *f;
static void drain(void)
{   struct AppMessage *am;
    while ((am = (struct AppMessage *)GetMsg(mp))) {
        fprintf(f, "type %ld id %ld ud %ld args %ld %s\n", (long)am->am_Type, (long)am->am_ID, (long)am->am_UserData, (long)am->am_NumArgs, am->am_NumArgs ? (char *)am->am_ArgList[0].wa_Name : "-");
        fflush(f); ReplyMsg((struct Message *)am); } }
int main(int argc, char **argv)
{   char log[80], t[4][40]; const char *n = argc > 1 ? argv[1] : "zapp"; BOOL churn = argc > 2; ULONG key = 0; long rounds = 0;
    struct TagItem tk[] = {{WBAPPMENUA_CommandKeyString, (ULONG)"9"}, {TAG_DONE}}, tt[] = {{WBAPPMENUA_GetKey, (ULONG)&key}, {TAG_DONE}}, ts[] = {{WBAPPMENUA_UseKey, 0}, {TAG_DONE}};
    struct DiskObject *d; struct Window *w; APTR ic, m1, m2, m3, aw;
    WorkbenchBase = OpenLibrary("workbench.library", 39); IconBase = OpenLibrary("icon.library", 39); IntuitionBase = (void *)OpenLibrary("intuition.library", 39);
    sprintf(log, "Work:%s.log", n); if (!(f = fopen(log, "w")) || !(mp = CreateMsgPort())) return 20;
    sprintf(t[0], "%s icon", n); sprintf(t[1], "%s item", n); sprintf(t[2], "%s title", n); sprintf(t[3], "%s sub", n);
    d = GetDefDiskObject(WBDISK); d->do_Type = 0;
    w = OpenWindowTags(NULL, WA_Left, 1000, WA_Top, 560, WA_Width, 200, WA_Height, 60, WA_Title, (ULONG)n, WA_DragBar, TRUE, WA_Activate, FALSE, TAG_DONE);
    if (churn) SetTaskPri(FindTask(NULL), -1);
    do {
        ic = AddAppIconA(11, 12, t[0], mp, 0, d, NULL); m1 = AddAppMenuItemA(21, 22, t[1], mp, tk); m2 = AddAppMenuItemA(31, 32, t[2], mp, tt);
        ts[0].ti_Data = key; m3 = AddAppMenuItemA(41, 42, t[3], mp, ts); aw = w ? AddAppWindowA(51, 52, w, mp, NULL) : NULL;
        if (!churn) { fprintf(f, "ready %d%d%d%d%d\n", !!ic, !!m1, !!m2, !!m3, !!aw); fflush(f);
            while (!(Wait(1UL << mp->mp_SigBit | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)) drain(); SetSignal(SIGBREAKF_CTRL_C, SIGBREAKF_CTRL_C); }
        if (aw) RemoveAppWindow(aw);
        if (m3) RemoveAppMenuItem(m3);
        if (m2) RemoveAppMenuItem(m2);
        if (m1) RemoveAppMenuItem(m1);
        if (ic) RemoveAppIcon(ic);
        drain(); rounds++; if (churn) Delay(1);     /* ramlib (priority 0) must get its turn, or no program can end */
    } while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C));
    fprintf(f, "end after %ld\n", rounds); fclose(f); if (w) CloseWindow(w);
    FreeDiskObject(d); DeleteMsgPort(mp); return 0;
}
