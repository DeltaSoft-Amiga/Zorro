/* what utext.c and utdraw.c both need to know of UTF-8 */
/* one character of s; FALSE if it is not UTF-8 */
static inline BOOL get(const UBYTE **sp, const UBYTE *end, ULONG *cp)
{
    static const ULONG least[4] = { 0, 0x80, 0x800, 0x10000 };
    const UBYTE *s = *sp;
    ULONG c = *s++;
    WORD k, i;
    if (c >= 0x80) {
        if ((c & 0xE0) == 0xC0)      { c &= 0x1F; k = 1; }
        else if ((c & 0xF0) == 0xE0) { c &= 0x0F; k = 2; }
        else if ((c & 0xF8) == 0xF0) { c &= 0x07; k = 3; }
        else return FALSE;
        for (i = 0; i < k; i++) {
            if (s >= end || (*s & 0xC0) != 0x80)
                return FALSE;
            c = (c << 6) | (*s++ & 0x3F);
        }
        if (c < least[k] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000))
            return FALSE;
    }
    *cp = c;
    *sp = s;
    return TRUE;
}

/* the letters nobody sees: joiners, marks of direction, BOM */
static inline BOOL unseen(ULONG c)
{
    return c < 32 || (c >= 0x7F && c < 0xA0) || c == 0xAD || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) ||
           (c >= 0x2060 && c <= 0x2069) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF;
}

/* a mark that goes on the letter before it */
static inline BOOL mark(ULONG c)
{
    return (c >= 0x300 && c < 0x370) || (c >= 0x591 && c <= 0x5BD) || c == 0x5BF || c == 0x5C1 || c == 0x5C2 ||
           (c >= 0x64B && c <= 0x65F) || c == 0x670;
}

