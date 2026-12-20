/*
 * zmktheme FROM/A,TO/A - write the icons of a Zorro theme bundle (made by
 * tools/mktheme.py) as .info files with icon.library (palette-mapped,
 * frameless), e.g.
 *
 *   zmktheme Mint-Y-48.ztb SYS:Utilities/Themes/Mint-Y
 */
#include <exec/memory.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <graphics/gfx.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <string.h>
#include <stdio.h>

static LONG rd(BPTR fh, void *buf, LONG n)
{
    return Read(fh, buf, n) == n;
}

int main(void)
{
    LONG args[2] = { 0, 0 };
    struct RDArgs *ra = ReadArgs((STRPTR)"FROM/A,TO/A", args, NULL);
    BPTR fh, lk;
    UBYTE hdr[8];
    ULONG count, i, made = 0;
    int rc = 10;

    if (!ra) {
        PrintFault(IoErr(), (STRPTR)"zmktheme");
        return 20;
    }
    {
        /* make TO and the folders above it */
        char d[256];
        char *c;
        strncpy(d, (char *)args[1], sizeof(d) - 1);
        d[sizeof(d) - 1] = 0;
        for (c = strchr(d, ':') ? strchr(d, ':') + 1 : d; ; c++) {
            if (*c == '/' || !*c) {
                char save = *c;
                *c = 0;
                if (!(lk = Lock((STRPTR)d, SHARED_LOCK)))
                    lk = CreateDir((STRPTR)d);
                if (lk)
                    UnLock(lk);
                *c = save;
                if (!save)
                    break;
            }
        }
    }
    if (!(fh = Open((STRPTR)args[0], MODE_OLDFILE))) {
        PrintFault(IoErr(), (STRPTR)args[0]);
        FreeArgs(ra);
        return 20;
    }
    if (!rd(fh, hdr, 8) || memcmp(hdr, "ZTB1", 4)) {
        Printf((STRPTR)"%s: not a Zorro theme bundle\n", args[0]);
        goto out;
    }
    count = *(ULONG *)(hdr + 4);
    for (i = 0; i < count; i++) {
        UBYTE nl, type;
        UWORD whn[3];
        char name[64], path[256];
        struct ColorRegister *p1, *p2;
        UBYTE *img;
        struct DiskObject *dob;
        LONG w, h, n;

        if (!rd(fh, &nl, 1) || nl >= sizeof(name) || !rd(fh, name, nl))
            break;
        name[nl] = 0;
        if (!rd(fh, &type, 1) || !rd(fh, whn, 6))
            break;
        w = whn[0]; h = whn[1]; n = whn[2];
        p1 = AllocVec(n * 3, MEMF_ANY);
        p2 = AllocVec(n * 3, MEMF_ANY);
        img = AllocVec(w * h, MEMF_ANY);
        if (!p1 || !p2 || !img || !rd(fh, p1, n * 3) || !rd(fh, p2, n * 3) || !rd(fh, img, w * h)) {
            FreeVec(p1); FreeVec(p2); FreeVec(img);
            break;
        }
        if ((dob = GetIconTags(NULL, ICONGETA_GetDefaultType, type, TAG_DONE))) {
            IconControl(dob,
                        ICONCTRLA_SetWidth, w,
                        ICONCTRLA_SetHeight, h,
                        ICONCTRLA_SetPaletteSize1, n,
                        ICONCTRLA_SetPalette1, (ULONG)p1,
                        ICONCTRLA_SetImageData1, (ULONG)img,
                        ICONCTRLA_SetTransparentColor1, 0,
                        ICONCTRLA_SetPaletteSize2, n,
                        ICONCTRLA_SetPalette2, (ULONG)p2,
                        ICONCTRLA_SetImageData2, (ULONG)img,
                        ICONCTRLA_SetTransparentColor2, 0,
                        ICONCTRLA_SetFrameless, TRUE,
                        TAG_DONE);
            dob->do_CurrentX = dob->do_CurrentY = NO_ICON_POSITION;
            snprintf(path, sizeof(path), "%s%s%s", (char *)args[1],
                     ((char *)args[1])[strlen((char *)args[1]) - 1] == ':' ? "" : "/", name);
            if (PutIconTags((STRPTR)path, dob, ICONPUTA_NotifyWorkbench, FALSE,
                            ICONPUTA_DropPlanarIconImage, TRUE, TAG_DONE))
                made++;
            else
                Printf((STRPTR)"could not write %s.info\n", (ULONG)path);
            FreeDiskObject(dob);
        }
        FreeVec(p1); FreeVec(p2); FreeVec(img);
    }
    Printf((STRPTR)"%lu of %lu icons written to %s\n", made, count, args[1]);
    rc = made == count ? 0 : 5;
out:
    Close(fh);
    FreeArgs(ra);
    return rc;
}
