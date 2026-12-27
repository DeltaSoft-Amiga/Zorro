/* utext - names in any alphabet: UTF-8 drawn with TrueType glyphs (utext.c) */
#ifndef UTEXT_H
#define UTEXT_H
#include <exec/types.h>
struct RastPort;
struct TextFont;
#define UT_DIR "FONTS:Unicode"          /* every .ttf in here is tried, in the order of their names */
/* A small system font (topaz 8) is no size for these letters: they are drawn
 * as for a line of 14, that much above and below the font's own */
#define UT_UP(ysize)   ((ysize) < 14 ? (14 - (ysize)) * 2 / 3 : 0)
#define UT_DOWN(ysize) ((ysize) < 14 ? 14 - (ysize) - UT_UP(ysize) : 0)
#define UT_LINE(ysize) ((ysize) < 14 ? 14 : (ysize))
BOOL ut_wide(const char *s, LONG n);        /* UTF-8 with something beyond ASCII */
LONG ut_length(struct RastPort *rp, const char *s, LONG n);
LONG ut_fit(struct RastPort *rp, const char *s, LONG n, LONG width);     /* bytes, never half a character */
void ut_text(struct RastPort *rp, const char *s, LONG n);                /* from the pen's place, as Text() */
void ut_prepare(struct TextFont *tf, const char *s, LONG n);             /* the owner's process: before others draw it */
void ut_free(void);
void ut_typed(char *s, ULONG len, BOOL wide);                           /* from the keyboard's letters to UTF-8 */
BOOL ut_typable(const char *s, char *out, ULONG len);                   /* and back; FALSE: not all of it */
BOOL ut_latin(const char *s, char *out, ULONG len);                     /* in Latin letters; FALSE: it has none */
/* utdraw.c, in Zorro.text: the same for strings that are ut_wide() */
LONG ud_length(struct RastPort *rp, const char *s, LONG n);
LONG ud_fit(struct RastPort *rp, const char *s, LONG n, LONG width);
void ud_text(struct RastPort *rp, const char *s, LONG n);
void ud_prepare(struct TextFont *tf, const char *s, LONG n);
void ud_free(void);
APTR *netmod_text(void);                                                /* netmod.c: its functions, loaded now if need be */
APTR *netmod_text_loaded(void);
#endif
