/*
 * zsel [LFORMAT text] [PANE n]
 *
 * Prints the files and folders selected in Zorro (the window used last):
 * on one line, each in quotes, for `backticks`:  copy `zsel` RAM:
 * With LFORMAT one line each: %s the full path, %n the name, %p the
 * folder, %% a "%". RC 5 when nothing is selected, 20 without Zorro.
 */
#include "zcmd.h"

static const char ver[] __attribute__((used)) = "$VER: zsel 1.0 (23.12.2026)";

static void put_format(const char *fmt, const char *path)
{
    BPTR out = Output();
    const char *name = (const char *)FilePart((STRPTR)path);
    for (; *fmt; fmt++) {
        if (*fmt != '%' || !fmt[1]) {
            FPutC(out, *fmt);
            continue;
        }
        switch (*++fmt) {
        case 's': FPuts(out, (STRPTR)path); break;
        case 'n': FPuts(out, (STRPTR)name); break;
        case 'p': FWrite(out, (STRPTR)path, 1, name - path); break;
        default:  FPutC(out, *fmt); break;
        }
    }
    FPutC(out, '\n');
}

int main(void)
{
    static char res[ZC_PATH], cmd[64], q[ZC_PATH + 8], pane[16];
    LONG args[2] = { 0, 0 };
    struct RDArgs *rd = ReadArgs((STRPTR)"LFORMAT/K,PANE/N/K", args, NULL);
    LONG n, i, rc;

    if (!rd) {
        PrintFault(IoErr(), (STRPTR)"zsel");
        return RETURN_FAIL;
    }
    pane[0] = 0;
    if (args[1])
        snprintf(pane, sizeof(pane), " PANE %ld", (long)*(LONG *)args[1]);
    snprintf(cmd, sizeof(cmd), "SELECTED%s", pane);
    rc = zrexx(cmd, res, sizeof(res));
    if (rc < 0) {
        say_err("zsel", "Zorro is not running", NULL);
        FreeArgs(rd);
        zc_close();
        return RETURN_FAIL;
    }
    n = rc == 0 ? atol(res) : 0;
    for (i = 1; i <= n && !ctrl_c(); i++) {
        snprintf(cmd, sizeof(cmd), "SELECTED INDEX %ld%s", (long)i, pane);
        if (zrexx(cmd, res, sizeof(res)) != 0 || !res[0])
            continue;
        if (args[0])
            put_format((char *)args[0], res);
        else {
            quoted(q, sizeof(q), res);
            if (i > 1)
                FPutC(Output(), ' ');
            FPuts(Output(), (STRPTR)q);
        }
    }
    if (n && !args[0])
        FPutC(Output(), '\n');
    FreeArgs(rd);
    zc_close();
    return n ? RETURN_OK : RETURN_WARN;
}
