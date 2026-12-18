/*
 * mkzicon - writes the icons of the Zorro distribution with icon.library
 * (OS 3.5+ palette-mapped images; the planar image is the system's
 * default one, for old systems).
 *
 *   mkzicon DIR/A
 * creates DIR/Zorro.info (tool), DIR/Install-Zorro.info (Installer
 * project) and DIR/Zorro.guide.info (MultiView project).
 */
#include <exec/types.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <string.h>
#include <stdio.h>

#include "zicon_data.h"

static STRPTR tool_tt[] = {
    (STRPTR)"(PATH=SYS:)",
    (STRPTR)"(SPLIT)",
    NULL
};
static STRPTR inst_tt[] = { (STRPTR)"APPNAME=Zorro", (STRPTR)"MINUSER=AVERAGE", NULL };

static BOOL put(const char *dir, const char *name, LONG type, const char *deftool,
                STRPTR *tt, BOOL custom)
{
    char path[256];
    struct DiskObject *dob = GetIconTags(NULL, ICONGETA_GetDefaultType, type, TAG_DONE);
    BOOL ok;
    if (!dob) {
        Printf((STRPTR)"no default icon for %s\n", (ULONG)name);
        return FALSE;
    }
    if (custom)
        IconControl(dob,
                    ICONCTRLA_SetWidth, ZIC_W,
                    ICONCTRLA_SetHeight, ZIC_H,
                    ICONCTRLA_SetPaletteSize1, ZIC_COLORS,
                    ICONCTRLA_SetPalette1, (ULONG)zic_pal,
                    ICONCTRLA_SetImageData1, (ULONG)zic_img1,
                    ICONCTRLA_SetTransparentColor1, 0,
                    ICONCTRLA_SetPaletteSize2, ZIC_COLORS,
                    ICONCTRLA_SetPalette2, (ULONG)zic_pal,
                    ICONCTRLA_SetImageData2, (ULONG)zic_img2,
                    ICONCTRLA_SetTransparentColor2, 0,
                    ICONCTRLA_SetFrameless, TRUE,
                    TAG_DONE);
    dob->do_CurrentX = dob->do_CurrentY = NO_ICON_POSITION;
    dob->do_ToolTypes = tt;
    dob->do_DefaultTool = (STRPTR)deftool;
    if (type == WBTOOL)
        dob->do_StackSize = 65536;
    snprintf(path, sizeof(path), "%s%s%s", dir,
             dir[strlen(dir) - 1] == ':' || dir[strlen(dir) - 1] == '/' ? "" : "/", name);
    ok = PutIconTags((STRPTR)path, dob, ICONPUTA_NotifyWorkbench, FALSE, TAG_DONE);
    Printf((STRPTR)"%s %s.info\n", (ULONG)(ok ? "wrote" : "FAILED"), (ULONG)path);
    /* the arrays are ours, not the icon's */
    dob->do_ToolTypes = NULL;
    dob->do_DefaultTool = NULL;
    FreeDiskObject(dob);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        Printf((STRPTR)"usage: mkzicon DIR\n");
        return 10;
    }
    put(argv[1], "Zorro", WBTOOL, NULL, tool_tt, TRUE);
    put(argv[1], "Install-Zorro", WBPROJECT, "SYS:System/Installer", inst_tt, FALSE);
    put(argv[1], "Zorro.guide", WBPROJECT, "SYS:Utilities/MultiView", NULL, FALSE);
    return 0;
}
