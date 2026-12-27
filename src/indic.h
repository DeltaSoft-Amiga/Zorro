#ifndef INDIC_H
#define INDIC_H
#ifdef INDIC_TEST
typedef unsigned char UBYTE; typedef unsigned short UWORD; typedef short WORD; typedef unsigned int ULONG; typedef int LONG; typedef int BOOL;
#define TRUE 1
#define FALSE 0
#else
#include <exec/types.h>
#endif
/* a sign of the font: where it goes and where the writing goes on, in the font's own units */
typedef struct { UWORD g; WORD y; LONG x, end; WORD first; } InGlyph;    /* first: the letter its syllable begins with */
typedef struct InPlan InPlan;
typedef ULONG (*InGlyphOf)(void *ref, ULONG c);         /* the font's glyph of a letter, 0: none */

BOOL in_letter(ULONG c);                                /* a letter of India?; one that all its scripts share? */
BOOL in_common(ULONG c);
LONG in_worksize(WORD max);
/* what is the same for all words of a font whose letters are of the script of c (work: in_worksize(1)); FALSE: it cannot */
LONG in_plansize(void);
BOOL in_open(InPlan *plan, const UBYTE *font, ULONG len, ULONG c, InGlyphOf of, void *ref, void *work);
/* the k letters of v (one script, joiners among them) as signs of the font: how many, -1: cannot */
WORD in_shape(InPlan *plan, const ULONG *v, WORD k, InGlyphOf of, void *ref, InGlyph *out, WORD max, void *work);
#endif
