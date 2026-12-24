/* just enough of AmigaOS for the parsers to run on Linux */
#ifndef SHIM_H
#define SHIM_H
#include <stdint.h>
#include <string.h>
#include <strings.h>
typedef uint8_t UBYTE; typedef int8_t BYTE; typedef uint16_t UWORD; typedef int16_t WORD; typedef uint32_t ULONG; typedef int32_t LONG;
typedef short BOOL; typedef void *APTR; typedef unsigned char *STRPTR; typedef long BPTR;
#define TRUE 1
#define FALSE 0
#define MEMF_ANY 0
#define MEMF_CLEAR 0x10000
#define MEMF_LARGEST 0x20000
#define DOS_FIB 2
#define SHARED_LOCK -2
#define MODE_OLDFILE 1005
#define OFFSET_BEGINNING -1
#define OFFSET_CURRENT 0
#define OFFSET_END 1
#define ST_ROOT 1
#define ST_USERDIR 2
#define ST_SOFTLINK 3
#define ST_FILE -3
struct DateStamp { LONG ds_Days, ds_Minute, ds_Tick; };
struct FileInfoBlock { LONG fib_DirEntryType; char fib_FileName[108]; LONG fib_Size; struct DateStamp fib_Date; };
extern const unsigned char *shim_d; extern long shim_n, shim_at;
static inline BPTR Open(STRPTR n, LONG m) { shim_at = 0; return 1; }
static inline void Close(BPTR f) { }
static inline LONG Read(BPTR f, void *b, LONG n) { if (n > shim_n - shim_at) n = shim_n - shim_at; if (n <= 0) return n < 0 && shim_at <= shim_n ? -1 : 0; memcpy(b, shim_d + shim_at, n); shim_at += n; return n; }
static inline LONG Seek(BPTR f, LONG o, LONG m) { long was = shim_at, to = m < 0 ? o : m ? shim_n + (long)o : shim_at + (long)o; if (to < 0 || to > shim_n) return -1; shim_at = to; return was; }
static inline BPTR Lock(STRPTR n, LONG m) { return 1; }
static inline void UnLock(BPTR l) { }
static inline BOOL Examine(BPTR l, struct FileInfoBlock *f) { f->fib_DirEntryType = ST_FILE; f->fib_Size = shim_n; return 1; }
static inline BOOL ExNext(BPTR l, struct FileInfoBlock *f) { return 0; }
void *malloc(size_t); void free(void *);
static inline void *AllocDosObject(ULONG t, void *x) { return malloc(sizeof(struct FileInfoBlock)); }
static inline void FreeDosObject(ULONG t, void *p) { free(p); }
static inline ULONG AvailMem(ULONG f) { return 16 << 20; }
static inline BOOL AddPart(STRPTR d, STRPTR f, ULONG n) { return 1; }
static inline LONG Stricmp(const void *a, const void *b) { return strcasecmp(a, b); }
static inline LONG Strnicmp(const void *a, const void *b, LONG n) { return strncasecmp(a, b, n); }
#endif
