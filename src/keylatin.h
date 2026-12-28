#ifndef KEYLATIN_H
#define KEYLATIN_H
/* The letter of a key pressed with Ctrl or Amiga; c: what the keymap says. A Greek or Russian keymap has no
 * Latin letters: there it is the letter printed on the key of an American keyboard */
static UBYTE key_latin(UWORD code, UBYTE c)
{
    static const char row[3][11] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
    if (c && c < 128)
        return c;
    if (code >= 0x10 && code < 0x1A) return row[0][code - 0x10];
    if (code >= 0x20 && code < 0x29) return row[1][code - 0x20];
    if (code >= 0x31 && code < 0x38) return row[2][code - 0x31];
    return c;
}
#endif
