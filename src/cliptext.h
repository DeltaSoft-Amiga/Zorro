/* Text between the clipboard and string.gadget's fields: shared by strfield.c (Zorro, ZorroNet) and ZorroClip.
 * Included once, after the prototypes */
#include "keylatin.h"

/* ZorroClip stands before string.gadget's own dispatcher and calls that; a class of ours: NULL, the superclass */
typedef ULONG (*Dispatch)(register Class *cl __asm("a0"), register Object *o __asm("a2"), register Msg msg __asm("a1"));

/* The first line of the clipboard that is not empty, without control characters; its length */
static LONG clip_line(char *out, LONG room)
{
    struct IFFHandle *iff;
    LONG n = 0;
    BOOL end = FALSE;
    if ((iff = AllocIFF())) {
        if ((iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP))) {
            InitIFFasClip(iff);
            if (!OpenIFF(iff, IFFF_READ)) {
                if (!StopChunk(iff, MAKE_ID('F','T','X','T'), MAKE_ID('C','H','R','S')))
                    while (!end && !ParseIFF(iff, IFFPARSE_SCAN)) {
                        UBYTE b[64];
                        LONG k, i;
                        while (!end && (k = ReadChunkBytes(iff, b, sizeof(b))) > 0)
                            for (i = 0; i < k && !end; i++) {
                                UBYTE c = b[i] == '\t' ? ' ' : b[i];
                                if (c == '\n' || c == '\r')
                                    end = n > 0;
                                else if (c >= 32 && c != 127) {
                                    if (n < room) out[n++] = c;
                                    else end = TRUE;
                                }
                            }
                    }
                CloseIFF(iff);
            }
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    return n;
}

/* text to the clipboard, for every program. The bytes are the names' own */
BOOL text_to_clipboard(const char *s, LONG n)
{
    struct IFFHandle *iff;
    BOOL ok = FALSE;
    if (!IFFParseBase && !(IFFParseBase = OpenLibrary((STRPTR)"iffparse.library", 39)))
        return FALSE;
    if ((iff = AllocIFF())) {
        if ((iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP))) {
            InitIFFasClip(iff);
            if (!OpenIFF(iff, IFFF_WRITE)) {
                ok = !PushChunk(iff, MAKE_ID('F','T','X','T'), ID_FORM, IFFSIZE_UNKNOWN) &&
                     !PushChunk(iff, 0, MAKE_ID('C','H','R','S'), IFFSIZE_UNKNOWN) &&
                     WriteChunkBytes(iff, (APTR)s, n) == n &&
                     !PopChunk(iff) && !PopChunk(iff);
                CloseIFF(iff);
            }
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    return ok;
}

/* the letter of a key; *native: the keymap has it, so string.gadget knows it as well */
static UBYTE clip_key(struct InputEvent *ie, BOOL *native)
{
    struct InputEvent k = *ie;
    UBYTE b[4], c;
    k.ie_NextEvent = NULL;
    k.ie_Qualifier = 0;
    k.ie_EventAddress = NULL;                   /* no dead key before it */
    c = MapRawKey(&k, (STRPTR)b, sizeof(b), NULL) == 1 ? b[0] : 0;
    *native = c && c < 128;
    return key_latin(k.ie_Code, c);
}

/* the text of a field and what is marked in it, or the cursor (from == to); its length */
static LONG field_range(Object *o, STRPTR *was, LONG *from, LONG *to)
{
    ULONG mark = ~0UL, at = 0;
    LONG len;
    *was = NULL;
    GetAttr(STRINGA_TextVal, o, (ULONG *)was);
    GetAttr(STRINGA_BufferPos, o, &at);
    GetAttr(STRINGA_Mark, o, &mark);
    len = *was ? strlen((char *)*was) : 0;
    *from = *to = (WORD)at < 0 ? 0 : (WORD)at > len ? len : (WORD)at;
    if ((WORD)(mark >> 16) >= 0 && (WORD)mark >= (WORD)(mark >> 16) && (WORD)mark < len) {
        *from = mark >> 16;                     /* both ends are in it */
        *to = (WORD)mark + 1;
    }
    return len;
}

static LONG field_copy(Object *o, char *out, LONG room)
{
    STRPTR was;
    LONG from, to, n;
    field_range(o, &was, &from, &to);
    n = to - from > room ? room : to - from;
    if (n > 0)
        CopyMem(was + from, out, n);
    return n;
}

/* string.gadget 47 draws a change itself only when no class stands on its own */
static void draw_change(Object *o, struct GadgetInfo *gi)
{
    struct RastPort *rp;
    if (gi && (rp = ObtainGIRPort(gi))) {
        DoMethod(o, GM_RENDER, (ULONG)gi, (ULONG)rp, GREDRAW_UPDATE);
        ReleaseGIRPort(rp);
    }
}

static void field_set(Class *cl, Object *o, struct GadgetInfo *gi, Dispatch d, struct TagItem *tags)
{
    struct opSet set;
    set.MethodID = OM_SET;
    set.ops_AttrList = tags;
    set.ops_GInfo = gi;
    if ((d ? d(cl, o, (Msg)&set) : DoSuperMethodA(cl, o, (Msg)&set)) && (!d || OCLASS(o) != cl))
        draw_change(o, gi);
}

static void field_mark_all(Class *cl, Object *o, struct GadgetInfo *gi, Dispatch d)
{
    struct TagItem tags[2];
    STRPTR was;
    LONG from, to, len = field_range(o, &was, &from, &to);
    if (len) {
        tags[0].ti_Tag = STRINGA_Mark; tags[0].ti_Data = len - 1;
        tags[1].ti_Tag = TAG_DONE;
        field_set(cl, o, gi, d, tags);
    }
}

/* n bytes at the cursor, or in the place of what is marked; as many as go in. n 0: take away what is marked */
static BOOL field_replace(Class *cl, Object *o, struct GadgetInfo *gi, Dispatch d, const char *s, LONG n, LONG max)
{
    STRPTR was;
    LONG from, to, len = field_range(o, &was, &from, &to), room = max - 1 - (len - (to - from));
    BOOL cut = !n;
    char *t;

    if (n > room)                               /* not half a letter of UTF-8 */
        for (n = room; n > 0 && ((UBYTE)s[n] & 0xC0) == 0x80; n--) ;
    if ((cut ? to > from : n > 0) && (t = AllocVec(len + n + 1, MEMF_ANY))) {
        struct TagItem tags[4];
        CopyMem(was, t, from);
        CopyMem((APTR)s, t + from, n);
        CopyMem(was + to, t + from + n, len - to);
        t[len - (to - from) + n] = 0;
        tags[0].ti_Tag = STRINGA_Mark;      tags[0].ti_Data = ~0UL;
        tags[1].ti_Tag = STRINGA_TextVal;   tags[1].ti_Data = (ULONG)t;
        tags[2].ti_Tag = STRINGA_BufferPos; tags[2].ti_Data = from + n;
        tags[3].ti_Tag = TAG_DONE;
        field_set(cl, o, gi, d, tags);
        FreeVec(t);
        return TRUE;
    }
    return FALSE;
}
