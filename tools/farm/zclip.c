/* zclip GET | PUT TEXT | PUTFILE NAME | CLEAR - test helper: the text of the system's clipboard (unit 0, FTXT) */
#include <exec/memory.h>
#include <devices/clipboard.h>
#include <libraries/iffparse.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/iffparse.h>
#include <string.h>
#include <stdio.h>
#define FTXT MAKE_ID('F','T','X','T')
#define CHRS MAKE_ID('C','H','R','S')
struct Library *IFFParseBase;
int main(int c, char **v)
{
    struct IFFHandle *iff;
    BOOL put = c > 1 && v[1][0] == 'P', file = c > 1 && !strcmp(v[1], "PUTFILE");
    static char b[70000];
    int r = 20;
    LONG n = 0;
    if (!(IFFParseBase = OpenLibrary("iffparse.library", 39))) return 20;
    if ((iff = AllocIFF())) {
        if ((iff->iff_Stream = (ULONG)OpenClipboard(0))) {
            InitIFFasClip(iff);
            if (!OpenIFF(iff, put || (c > 1 && v[1][0] == 'C') ? IFFF_WRITE : IFFF_READ)) {
                if (file) { BPTR f = Open(v[2], MODE_OLDFILE); if (f) { n = Read(f, b, sizeof(b)); Close(f); } }
                else if (put && c > 2) { strcpy(b, v[2]); n = strlen(b); }
                if (put || (c > 1 && v[1][0] == 'C')) {
                    if (!PushChunk(iff, FTXT, ID_FORM, IFFSIZE_UNKNOWN)) {
                        if (put && !PushChunk(iff, 0, CHRS, IFFSIZE_UNKNOWN)) { LONG i, k; for (i = 0; i < n; i += k) { k = n - i > 4096 ? 4096 : n - i; if (WriteChunkBytes(iff, b + i, k) != k) { printf("WRITE FAILED at %ld\n", (long)i); break; } } PopChunk(iff); }
                        PopChunk(iff); r = 0;
                    }
                } else {
                    StopChunk(iff, FTXT, CHRS);
                    printf("CLIP[");
                    while (!ParseIFF(iff, IFFPARSE_SCAN)) { n = ReadChunkBytes(iff, b, sizeof(b)); if (n > 0) fwrite(b, 1, n, stdout); }
                    printf("]\n"); r = 0;
                }
                CloseIFF(iff);
            } else printf("CLIP-NONE\n");
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    CloseLibrary(IFFParseBase);
    return r;
}
