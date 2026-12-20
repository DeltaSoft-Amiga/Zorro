/*
 * settt FILE/A,TT/M - test helper: replace the tool types of FILE.info
 * (no TT: show them)
 */
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>

int main(void)
{
    LONG args[2] = { 0, 0 };
    struct RDArgs *rd = ReadArgs((STRPTR)"FILE/A,TT/M", args, NULL);
    struct DiskObject *dob;
    int rc = 10;
    if (!rd) {
        PrintFault(IoErr(), (STRPTR)"settt");
        return 20;
    }
    if ((dob = GetDiskObject((STRPTR)args[0]))) {
        if (args[1]) {
            dob->do_ToolTypes = (STRPTR *)args[1];
            rc = PutDiskObject((STRPTR)args[0], dob) ? 0 : 10;
        } else {
            STRPTR *t;
            for (t = (STRPTR *)dob->do_ToolTypes; t && *t; t++)
                Printf((STRPTR)"%s\n", (ULONG)*t);
            rc = 0;
        }
        FreeDiskObject(dob);
    }
    FreeArgs(rd);
    return rc;
}
