/* zfs DIR - what each question to the file system costs, in a drawer with many files (ms for each file) */
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/exall.h>
#include <exec/memory.h>
#include <stdio.h>
#include <string.h>
static char names[1200][32], p[400], buf[65536];
static int n;
static struct DateStamp a;
static void t0(void) { DateStamp(&a); }
static void t1(const char *what, int k) { struct DateStamp b; long t; DateStamp(&b); t = (b.ds_Minute - a.ds_Minute) * 3000 + b.ds_Tick - a.ds_Tick; printf("%-44s %5ld ms, %ld.%02ld each\n", what, t * 20, t * 20 / (k ? k : 1), t * 2000 / (k ? k : 1) % 100); }
int main(int c, char **v)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL); BPTR l, f; int i; struct ExAllControl *e = AllocDosObject(DOS_EXALLCONTROL, NULL); BOOL more; struct DateStamp ds; LONG k;
    if (c < 2) return 20;
    DateStamp(&ds); l = Lock(v[1], SHARED_LOCK); t0(); Examine(l, fib); while (ExNext(l, fib) && n < 1200) if (fib->fib_DirEntryType < 0) strcpy(names[n++], fib->fib_FileName); t1("ExNext", n);
    t0(); do { more = ExAll(l, (APTR)buf, 16384, ED_COMMENT, e); } while (more); t1("ExAll", n);
    t0(); for (i = 0; i < n; i++) { sprintf(p, "%s/%s", v[1], names[i]); if ((f = Lock(p, SHARED_LOCK))) UnLock(f); } t1("Lock, full path", n);
    t0(); for (i = 0; i < n; i++) { sprintf(p, "%s/%sx", v[1], names[i]); if ((f = Lock(p, SHARED_LOCK))) UnLock(f); } t1("Lock of a file that is not there", n);
    t0(); for (i = 0; i < n; i++) { sprintf(p, "%s/%s", v[1], names[i]); if ((f = Open(p, MODE_OLDFILE))) Close(f); } t1("Open, Close", n);
    t0(); for (i = 0; i < n; i++) { sprintf(p, "%s/%s", v[1], names[i]); if ((f = Open(p, MODE_OLDFILE))) { Read(f, buf, 32768); Close(f); } } t1("Open, Read, Close", n);
    CurrentDir(l); t0(); for (i = 0; i < n; i++) if ((f = Lock(names[i], SHARED_LOCK))) UnLock(f); t1("Lock, by name in the drawer", n);
    t0(); for (i = 0; i < n; i++) if ((f = Open(names[i], MODE_OLDFILE))) Close(f); t1("Open, Close, by name", n);
    t0(); for (i = 0; i < n; i++) SetFileDate(names[i], &ds); t1("SetFileDate, by name", n);
    t0(); for (i = 0; i < n; i++) SetProtection(names[i], 0); t1("SetProtection, by name", n);
    { BPTR o = CreateDir("/zfsnew"); if (o) { ChangeMode(CHANGE_LOCK, o, SHARED_LOCK); CurrentDir(o);
      t0(); for (i = 0; i < n; i++) if ((f = Open(names[i], MODE_NEWFILE))) Close(f); t1("Open new, Close", n);
      t0(); for (i = 0; i < n; i++) if ((f = Open(names[i], MODE_NEWFILE))) { Write(f, names, 20); Close(f); } t1("Open over the old, Write, Close", n);
      t0(); for (i = 0; i < n; i++) DeleteFile(names[i]); t1("DeleteFile", n);
      t0(); for (i = n - 1; i >= 0; i--) if ((f = Open(names[i], MODE_NEWFILE))) Close(f); t1("Open new, the last first", n);
      t0(); for (i = 0; i < n; i++) DeleteFile(names[i]); t1("DeleteFile, the last first", n);
      CurrentDir(l); UnLock(o); DeleteFile("/zfsnew"); } }
    for (k = 4096; k <= 65536; k *= 4) if (c > 2 && (f = Open(v[2], MODE_OLDFILE))) { LONG q, all = 0; t0(); while ((q = Read(f, buf, k)) > 0) all += q; sprintf(p, "Read of %ld KB, %ld at a time", (long)all >> 10, (long)k); t1(p, all >> 10); Close(f); }
    CurrentDir(0); UnLock(l); return 0;
}
