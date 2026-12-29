/*
 * ZorroKeys - the languages of the keyboard: Alt+Shift, left Amiga+Space or a click on the sign at the right end of the
 * screen's bar goes to the next one; the right button on the sign opens the settings.
 *
 * ZorroKeys [KEEP|QUIT]. ENV:Zorro/Keys has a line Layout=<keymap> for each language, at most eight.
 *
 * One keymap of our own is the system's default. A change copies the tables of the chosen keymap into it, so Shells
 * that are open follow: they keep pointers to the tables. For the same reason that keymap stays in memory when the
 * program ends, and the next start takes it again. While Ctrl or an Amiga key is down the tables are those of a keymap
 * with Latin letters: Greek has none, and no menu key or Ctrl+C would work.
 *
 * see_key() runs in input.device, before the programs get the event.
 */
#define ZT_NAME "ZorroKeys"
#define ZT_PORT "ZORROKEYS"
#include "zt.h"
#include <devices/inputevent.h>
#include <exec/semaphores.h>
#include <graphics/layers.h>
#include <libraries/commodities.h>
#include <libraries/locale.h>
#include <proto/commodities.h>
#include <proto/keymap.h>
#include <proto/locale.h>

static const char ver[] __attribute__((used)) = "$VER: ZorroKeys 1.0 (29.12.2026)";
void gui_pasted(void) {}

#define LO 64
#define HI 56

/* stays in memory for ever, under the name of its semaphore */
typedef struct {
    struct SignalSemaphore sem;
    char   semname[16];
    struct KeyMapNode node;             /* its name is that of the keymap in it: programs look at it (Zorro's kbset()) */
    char   name[32];
    ULONG  lo[LO], hi[HI];
    UBYTE  lotypes[LO], hitypes[HI], locaps[LO / 8], lorep[LO / 8], hicaps[HI / 8], hirep[HI / 8];
} Ours;
static Ours *ours;

#define MAXLAY 8
typedef struct {
    char name[32], label[4];
    struct KeyMap *map;
    BOOL latin;
} Layout;
static Layout lay[MAXLAY];
static volatile int nlay, cur;
static struct KeyMap *latinmap;         /* for Ctrl and Amiga */

static struct Task *me;
static BYTE changesig = -1, setsig = -1;
static volatile BOOL on = TRUE;
static BOOL latin_now;                  /* the tables are latinmap's for a moment */

/* ------------------------------------------------------------------ */
/* keymaps                                                             */

static void fill(struct KeyMap *k)
{
    Forbid();
    CopyMem(k->km_LoKeyMap, ours->lo, sizeof(ours->lo));
    CopyMem(k->km_HiKeyMap, ours->hi, sizeof(ours->hi));
    CopyMem(k->km_LoKeyMapTypes, ours->lotypes, LO);
    CopyMem(k->km_HiKeyMapTypes, ours->hitypes, HI);
    CopyMem(k->km_LoCapsable, ours->locaps, LO / 8);
    CopyMem(k->km_LoRepeatable, ours->lorep, LO / 8);
    CopyMem(k->km_HiCapsable, ours->hicaps, HI / 8);
    CopyMem(k->km_HiRepeatable, ours->hirep, HI / 8);
    Permit();
}

static void go_to(int i)
{
    Forbid();
    if (i >= 0 && i < nlay) {
        cur = i;
        strcpy(ours->name, lay[i].name);
        latin_now = FALSE;
        fill(lay[i].map);
        /* (Prefs/Input may have put another one there) */
        if (AskKeyMapDefault() != &ours->node.kn_KeyMap)
            SetKeyMapDefault(&ours->node.kn_KeyMap);
    }
    Permit();
}

static BOOL take_ours(void)
{
    Forbid();
    ours = (Ours *)FindSemaphore((STRPTR)"ZorroKeys map 1");
    Permit();
    if (ours)
        return TRUE;
    if (!(ours = AllocVec(sizeof(Ours), MEMF_PUBLIC | MEMF_CLEAR)))
        return FALSE;
    strcpy(ours->semname, "ZorroKeys map 1");
    ours->node.kn_Node.ln_Name = ours->name;
    ours->node.kn_KeyMap.km_LoKeyMapTypes = ours->lotypes;
    ours->node.kn_KeyMap.km_LoKeyMap = ours->lo;
    ours->node.kn_KeyMap.km_LoCapsable = ours->locaps;
    ours->node.kn_KeyMap.km_LoRepeatable = ours->lorep;
    ours->node.kn_KeyMap.km_HiKeyMapTypes = ours->hitypes;
    ours->node.kn_KeyMap.km_HiKeyMap = ours->hi;
    ours->node.kn_KeyMap.km_HiCapsable = ours->hicaps;
    ours->node.kn_KeyMap.km_HiRepeatable = ours->hirep;
    ours->sem.ss_Link.ln_Name = ours->semname;
    ours->sem.ss_Link.ln_Pri = 0;
    AddSemaphore(&ours->sem);
    return TRUE;
}

/* The keymap with that name: in memory already, else from the disk; as the system does, it stays in the list of
 * keymap.resource. */
static struct KeyMap *find_map(const char *name)
{
    static const char *const dirs[] = { "KEYMAPS:", "DEVS:Keymaps", "SYS:Storage/Keymaps" };
    struct KeyMapResource *kr = OpenResource((STRPTR)"keymap.resource");
    struct KeyMapNode *n;
    char p[80];
    int i;
    if (!kr)
        return NULL;
    Forbid();
    n = (struct KeyMapNode *)FindName(&kr->kr_List, (STRPTR)name);
    Permit();
    for (i = 0; !n && i < 3; i++) {
        BPTR l, seg = 0;
        strcpy(p, dirs[i]);
        if (!AddPart((STRPTR)p, (STRPTR)name, sizeof(p)))
            break;
        if ((l = Lock((STRPTR)p, SHARED_LOCK))) {
            UnLock(l);
            seg = LoadSeg((STRPTR)p);
        }
        if (seg) {
            n = (struct KeyMapNode *)((ULONG *)BADDR(seg) + 1);
            if (!n->kn_Node.ln_Name || !TypeOfMem(n->kn_Node.ln_Name) || !n->kn_KeyMap.km_LoKeyMap ||
                !TypeOfMem(n->kn_KeyMap.km_LoKeyMap) || Stricmp(n->kn_Node.ln_Name, (STRPTR)name)) {
                UnLoadSeg(seg);         /* this is no keymap */
                n = NULL;
                continue;
            }
            Forbid();
            AddHead(&kr->kr_List, (struct Node *)n);
            Permit();
        }
    }
    return n ? &n->kn_KeyMap : NULL;
}

static BOOL has_latin(struct KeyMap *k)
{
    struct InputEvent ie;
    UBYTE b[8];
    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = 0x33;                  /* C */
    return MapRawKey(&ie, (STRPTR)b, sizeof(b), k) == 1 && b[0] < 128;
}

static void label_of(const char *name, char *out)
{
    static const char *const known[] = { "usa", "EN", "usa0", "EN", "usa1", "EN", "usa2", "DV", "gb", "UK", "greek", "GR",
        "d", "DE", "f", "FR", "i", "IT", "e", "ES", "s", "SE", "n", "NO", "dk", "DK", "po", "PT", "cdn", "CA", "pl", "PL", "polska", "PL",
        "ch1", "CH", "ch2", "CH", "b", "BE", "tr", "TR", "hu", "HU", "is", "IS", "nl", "NL", "br", "BR", NULL };
    int i;
    for (i = 0; known[i]; i += 2)
        if (!Stricmp((STRPTR)name, (STRPTR)known[i])) {
            strcpy(out, known[i + 1]);
            return;
        }
    out[0] = ToUpper(name[0]);
    out[1] = name[1] ? ToUpper(name[1]) : 0;
    out[2] = 0;
}

static BOOL add_layout(const char *name)
{
    struct KeyMap *k;
    int i;
    if (!name[0] || nlay >= MAXLAY || strlen(name) >= sizeof(lay[0].name))
        return FALSE;
    for (i = 0; i < nlay; i++)
        if (!Stricmp((STRPTR)lay[i].name, (STRPTR)name))
            return FALSE;
    if (!(k = find_map(name)))
        return FALSE;
    strcpy(lay[nlay].name, name);
    label_of(name, lay[nlay].label);
    lay[nlay].map = k;
    lay[nlay].latin = has_latin(k);
    nlay++;
    return TRUE;
}

/* the name of the keymap that the system has now */
static const char *map_name(void)
{
    struct KeyMap *k = AskKeyMapDefault();
    const char *n = k ? ((struct Node *)((UBYTE *)k - sizeof(struct Node)))->ln_Name : NULL;
    return n && TypeOfMem((APTR)n) && strlen(n) < 32 ? n : "";
}

static void read_layouts(void)
{
    static char now[32], line[80];
    BPTR f;
    int i;
    strcpy(now, map_name());
    nlay = 0;
    if ((f = Open((STRPTR)"ENV:Zorro/Keys", MODE_OLDFILE))) {
        while (FGets(f, (STRPTR)line, sizeof(line))) {
            const char *v = value_of(line, "Layout");
            if (v) {
                line[strcspn(line, "\r\n")] = 0;
                add_layout(v);
            }
        }
        Close(f);
    }
    if (!nlay) {                        /* never set: English, the one of now, and Greek for a Greek system */
        struct Library *LocaleBase;
        add_layout("usa");
        add_layout(now);
        if ((LocaleBase = OpenLibrary((STRPTR)"locale.library", 38))) {
            struct Locale *l = OpenLocale(NULL);
            if (l) {
                if (!Strnicmp(l->loc_LanguageName, (STRPTR)"greek", 5) || !Strnicmp(l->loc_LanguageName, (STRPTR)"ellin", 5))
                    add_layout("greek");
                CloseLocale(l);
            }
            CloseLibrary(LocaleBase);
        }
    }
    if (!nlay) {                        /* a keymap that is in no list: with what it is */
        struct KeyMap *k = AskKeyMapDefault();
        if (k && k != &ours->node.kn_KeyMap) {
            strcpy(lay[0].name, now[0] ? now : "?");
            label_of(lay[0].name, lay[0].label);
            lay[0].map = k;
            lay[0].latin = has_latin(k);
            nlay = 1;
        }
    }
    latinmap = NULL;
    for (i = 0; i < nlay && !latinmap; i++)
        if (lay[i].latin)
            latinmap = lay[i].map;
    if (!latinmap)
        latinmap = find_map("usa");
    for (i = cur = 0; i < nlay; i++)
        if (!Stricmp((STRPTR)lay[i].name, (STRPTR)now))
            cur = i;
}

/* ------------------------------------------------------------------ */
/* the sign in the screen's bar                                        */

static struct Screen *scr;
static struct Window *volatile sign;
static struct DrawInfo *dri;

static void draw_sign(void)
{
    struct RastPort *rp;
    const char *t;
    WORD wd, x;
    if (!sign || !nlay)
        return;
    rp = sign->RPort;
    t = lay[cur].label;
    SetFont(rp, dri->dri_Font);
    wd = TextLength(rp, (STRPTR)t, strlen(t));
    x = (sign->Width - wd) / 2;
    SetDrMd(rp, JAM1);
    SetAPen(rp, dri->dri_Pens[FILLPEN]);
    RectFill(rp, 0, 0, sign->Width - 1, sign->Height - 1);
    SetAPen(rp, dri->dri_Pens[FILLTEXTPEN]);
    Move(rp, x, (sign->Height - dri->dri_Font->tf_YSize) / 2 + dri->dri_Font->tf_Baseline);
    Text(rp, (STRPTR)t, strlen(t));
}

static void close_sign(void)
{
    struct Window *s = sign;
    Forbid();
    sign = NULL;                        /* see_key() looks at it */
    Permit();
    if (s) CloseWindow(s);
    if (dri) FreeScreenDrawInfo(scr, dri);
    if (scr) UnlockPubScreen(NULL, scr);
    dri = NULL;
    scr = NULL;
}

static void open_sign(void)
{
    struct Gadget *g;
    WORD right, wd = 0, k;
    int i;
    struct RastPort rp;
    if (sign || !(scr = LockPubScreen(NULL)))
        return;
    if (!(dri = GetScreenDrawInfo(scr))) {
        close_sign();
        return;
    }
    right = scr->Width;
    for (g = scr->FirstGadget; g; g = g->NextGadget)
        if (g->GadgetType & GTYP_SYSGADGET) {
            WORD l = g->LeftEdge + (g->Flags & GFLG_RELRIGHT ? scr->Width - 1 : 0);
            if (l > scr->Width / 2 && l < right)
                right = l;
        }
    if (right == scr->Width)
        right -= 24;
    InitRastPort(&rp);
    SetFont(&rp, dri->dri_Font);
    for (i = 0; i < nlay; i++)
        if ((k = TextLength(&rp, (STRPTR)lay[i].label, strlen(lay[i].label))) > wd)
            wd = k;
    wd += 10;
    sign = OpenWindowTags(NULL, WA_Left, right - wd - 1, WA_Top, 0, WA_Width, wd, WA_Height, scr->BarHeight,
                          WA_PubScreen, (ULONG)scr, WA_Borderless, TRUE, WA_SmartRefresh, TRUE, WA_NoCareRefresh, TRUE,
                          WA_RMBTrap, TRUE, WA_Activate, FALSE, WA_IDCMP, 0, TAG_DONE);
    if (!sign)
        close_sign();
    draw_sign();
}

/* the pointer is on the sign, and nothing covers it there */
static BOOL on_sign(void)
{
    struct Window *s = sign;
    struct Layer *l;
    WORD x, y;
    if (!s || IntuitionBase->FirstScreen != s->WScreen)
        return FALSE;
    x = s->WScreen->MouseX;
    y = s->WScreen->MouseY;
    if (x < s->LeftEdge || y < s->TopEdge || x >= s->LeftEdge + s->Width || y >= s->TopEdge + s->Height)
        return FALSE;
    for (l = s->WLayer ? s->WLayer->front : NULL; l; l = l->front)
        if (x >= l->bounds.MinX && x <= l->bounds.MaxX && y >= l->bounds.MinY && y <= l->bounds.MaxY)
            return FALSE;
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* the keys, in input.device                                           */

#define SHIFTS (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)
#define ALTS   (IEQUALIFIER_LALT | IEQUALIFIER_RALT)
#define COMMANDS (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)

static void next_one(void)
{
    if (nlay > 1)
        go_to((cur + 1) % nlay);
    else
        Signal(me, 1L << setsig);       /* there is only one: which more? */
    Signal(me, 1L << changesig);
}

static void see_key(CxMsg *m, CxObj *o)
{
    static const UWORD bit[8] = { IEQUALIFIER_LSHIFT, IEQUALIFIER_RSHIFT, 0, IEQUALIFIER_CONTROL,
                                  IEQUALIFIER_LALT, IEQUALIFIER_RALT, IEQUALIFIER_LCOMMAND, IEQUALIFIER_RCOMMAND };
    static BOOL armed, used, eat_l, eat_r, eat_space;
    struct InputEvent *ie = (struct InputEvent *)CxMsgData(m);
    UWORD c, q, own;
    BOOL up;
    (void)o;
    if (!ie || !on || !nlay)
        return;
    c = ie->ie_Code & ~IECODE_UP_PREFIX;
    up = (ie->ie_Code & IECODE_UP_PREFIX) != 0;
    q = ie->ie_Qualifier;
    if (ie->ie_Class == IECLASS_RAWMOUSE) {
        if (ie->ie_Code == IECODE_NOBUTTON)
            return;
        armed = FALSE;
        used = TRUE;
        if (c == IECODE_LBUTTON) {
            if (!up && !(q & IEQUALIFIER_RBUTTON) && on_sign()) {
                eat_l = TRUE;
                next_one();
            } else if (!up || !eat_l)
                return;
            else
                eat_l = FALSE;
        } else if (c == IECODE_RBUTTON) {
            if (!up && !(q & IEQUALIFIER_LEFTBUTTON) && on_sign()) {
                eat_r = TRUE;
                Signal(me, 1L << setsig);
            } else if (!up || !eat_r)
                return;
            else
                eat_r = FALSE;
        } else
            return;
        ie->ie_Code = IECODE_NOBUTTON;  /* no window is made active by it */
        ie->ie_Qualifier &= ~(IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON);
        return;
    }
    if (ie->ie_Class != IECLASS_RAWKEY)
        return;
    own = c >= 0x60 && c <= 0x67 ? bit[c - 0x60] : 0;
    q &= ~own;
    if (own & (SHIFTS | ALTS)) {
        if (up) {
            if (armed)
                next_one();
            armed = FALSE;
        } else {
            if (!(q & (SHIFTS | ALTS)))
                used = FALSE;           /* the first of them */
            armed = !used && !(q & COMMANDS) && (q & (own & SHIFTS ? ALTS : SHIFTS));
        }
    } else if (!up) {
        armed = FALSE;
        used = TRUE;
    }
    if (c == 0x40 && !up && (q & IEQUALIFIER_LCOMMAND) &&
        !(q & (SHIFTS | ALTS | IEQUALIFIER_CONTROL | IEQUALIFIER_RCOMMAND))) {
        if (!(q & IEQUALIFIER_REPEAT))
            next_one();
        eat_space = TRUE;
        ie->ie_Class = IECLASS_NULL;
    } else if (c == 0x40 && up && eat_space) {
        eat_space = FALSE;
        ie->ie_Class = IECLASS_NULL;
    }
    /* Latin letters while Ctrl or Amiga is down */
    if (!lay[cur].latin && latinmap) {
        BOOL want = ((q | (up ? 0 : own)) & COMMANDS) != 0;
        if (want != latin_now) {
            fill(want ? latinmap : lay[cur].map);
            latin_now = want;
        }
    }
}

/* ------------------------------------------------------------------ */
/* the settings                                                        */

enum { G_LIST = 1, G_START, G_SAVE, G_QUIT, G_CANCEL };
static struct Gadget *gad[8];
static struct List maps;
static struct ColumnInfo cols[] = { { 20, (STRPTR)"Sign", 0 }, { 80, (STRPTR)"Keymap", 0 }, { -1, NULL, 0 } };
#define MAXMAPS 100
static char mapname[MAXMAPS][32], maplabel[MAXMAPS][4];
static int nmaps;

static void list_map(const char *name, BOOL checked)
{
    struct Node *n;
    int i;
    if (nmaps >= MAXMAPS || strlen(name) >= 32)
        return;
    for (i = 0; i < nmaps; i++)
        if (!Stricmp((STRPTR)mapname[i], (STRPTR)name))
            return;
    strcpy(mapname[nmaps], name);
    label_of(name, maplabel[nmaps]);
    if ((n = AllocListBrowserNode(2, LBNA_CheckBox, TRUE, LBNA_Checked, checked, LBNA_UserData, (ULONG)mapname[nmaps],
            LBNA_Column, 0, LBNCA_Text, (ULONG)maplabel[nmaps], LBNA_Column, 1, LBNCA_Text, (ULONG)mapname[nmaps], TAG_DONE)))
        AddTail(&maps, n);
    nmaps++;
}

static int by_name(const void *a, const void *b)
{
    return Stricmp((STRPTR)a, (STRPTR)b);
}

static void list_maps(void)
{
    static const char *const dirs[] = { "DEVS:Keymaps", "SYS:Storage/Keymaps" };
    static char found[MAXMAPS][32];
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    int i, nf = 0;
    NewList(&maps);
    nmaps = 0;
    for (i = 0; i < nlay; i++)
        list_map(lay[i].name, TRUE);
    list_map("usa", FALSE);
    for (i = 0; fib && i < 2; i++) {
        BPTR l = Lock((STRPTR)dirs[i], SHARED_LOCK);
        if (l && Examine(l, fib))
            while (nf < MAXMAPS && ExNext(l, fib)) {
                ULONG k = strlen((char *)fib->fib_FileName);
                if (fib->fib_DirEntryType < 0 && k < 31 && !strchr((char *)fib->fib_FileName, '.'))
                    strcpy(found[nf++], (char *)fib->fib_FileName);
            }
        if (l) UnLock(l);
    }
    if (fib) FreeDosObject(DOS_FIB, fib);
    qsort(found, nf, 32, by_name);
    for (i = 0; i < nf; i++)
        list_map(found[i], FALSE);
}

static void open_settings(void)
{
    struct Screen *s;
    if (win) {
        WindowToFront(w);
        ActivateWindow(w);
        return;
    }
    if (!(s = LockPubScreen(NULL)))
        return;
    list_maps();
    win = WindowObject,
        WA_Title, (ULONG)"ZorroKeys - Keyboard Languages", WA_PubScreen, (ULONG)s,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE, WA_Activate, TRUE,
        WA_Width, 400, WA_Height, s->Height < 340 ? s->Height - s->BarHeight - 1 : 320,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_ParentGroup, VLayoutObject, LAYOUT_SpaceOuter, TRUE, LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddImage, LabelObject, LABEL_Text,
                (ULONG)"Mark the languages of your keyboard.\nAlt+Shift, left Amiga+Space or a click on the\nsign in the screen's bar goes to the next one.", LabelEnd,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gad[G_LIST] = ListBrowserObject, GA_ID, G_LIST, GA_RelVerify, TRUE,
                LISTBROWSER_Labels, (ULONG)&maps, LISTBROWSER_ColumnInfo, (ULONG)cols, LISTBROWSER_ColumnTitles, TRUE,
                LISTBROWSER_ShowSelected, FALSE, ListBrowserEnd, CHILD_MinHeight, 60,
            LAYOUT_AddChild, gad[G_START] = CheckBoxObject, GA_ID, G_START, GA_RelVerify, TRUE, GA_Selected, autostart(),
                GA_Text, (ULONG)"Start with _Zorro", End, CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, gad[G_SAVE] = ButtonObject, GA_ID, G_SAVE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Save", End,
                LAYOUT_AddChild, gad[G_QUIT] = ButtonObject, GA_ID, G_QUIT, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Turn Off", End,
                LAYOUT_AddChild, gad[G_CANCEL] = ButtonObject, GA_ID, G_CANCEL, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Cancel", End,
            LayoutEnd, CHILD_WeightedHeight, 0,
        LayoutEnd,
    WindowEnd;
    if (win && !(w = RA_OpenWindow(win))) {
        DisposeObject(win);
        win = NULL;
    }
    UnlockPubScreen(NULL, s);
}

static void close_settings(void)
{
    if (win)
        DisposeObject(win);
    win = NULL;
    w = NULL;
    FreeListBrowserList(&maps);
    NewList(&maps);
}

/* FALSE: none is marked */
static BOOL save_settings(void)
{
    static char text[MAXLAY * 40 + 1];
    char was[32];
    struct Node *n;
    ULONG c, at = 0, k = 0;
    int i;
    for (n = maps.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        char *name = NULL;
        c = 0;
        GetListBrowserNodeAttrs(n, LBNA_Checked, (ULONG)&c, LBNA_UserData, (ULONG)&name, TAG_DONE);
        if (c && name && k++ < MAXLAY)
            at += snprintf(text + at, sizeof(text) - at, "Layout=%s\n", name);
    }
    if (!k || k > MAXLAY) {
        request(k ? "Eight languages are the most." : "Mark one language at least.");
        return FALSE;
    }
    if (!save_text("Keys", text))
        request("The settings could not be written to ENVARC:.");
    c = 0;
    GetAttr(GA_Selected, (Object *)gad[G_START], &c);
    set_autostart(c != 0);
    strcpy(was, lay[cur].name);
    Forbid();                           /* see_key() uses them. (The disk is not waited for in there: Forbid() breaks then) */
    on = FALSE;
    Permit();
    fill(lay[cur].map);
    read_layouts();
    for (i = 0; i < nlay; i++)
        if (!strcmp(lay[i].name, was))
            break;
    go_to(i < nlay ? i : 0);
    on = TRUE;
    close_sign();                       /* the names may be wider */
    open_sign();
    return TRUE;
}

int main(int argc, char **argv)
{
    struct NewBroker nb = { NB_VERSION, (STRPTR)"ZorroKeys", (STRPTR)"ZorroKeys 1.0 (DeltaSoft-Amiga)",
                            (STRPTR)"Keyboard languages, Alt+Shift", NBU_UNIQUE, COF_SHOW_HIDE, 5, NULL, 0 };
    struct MsgPort *port = NULL;
    CxObj *broker = NULL, *see;
    BOOL done = FALSE, hidden;
    int rc = RETURN_FAIL;

    if (!resident_start(argc, argv, &hidden))
        return RETURN_OK;
    me = FindTask(NULL);
    ((struct Process *)me)->pr_WindowPtr = (APTR)-1;    /* no "please insert KEYMAPS:" */
    NewList(&maps);
    port = CreateMsgPort();
    changesig = AllocSignal(-1);
    setsig = AllocSignal(-1);
    if (!port || changesig < 0 || setsig < 0 || !take_ours())
        goto out;
    read_layouts();
    if (!nlay)
        goto out;
    nb.nb_Port = port;
    if (!(broker = CxBroker(&nb, NULL)))
        goto out;
    go_to(cur);
    open_sign();
    if ((see = CxCustom(see_key, 0)))
        AttachCxObj(broker, see);
    ActivateCxObj(broker, TRUE);
    rc = RETURN_OK;
    if (!hidden)
        open_settings();

    while (!done) {
        CxMsg *m;
        ULONG wm = 0, got, r;
        UWORD code;
        if (win)
            GetAttr(WINDOW_SigMask, win, &wm);
        got = Wait(SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F | 1L << port->mp_SigBit | 1L << changesig | 1L << setsig | wm);
        if (got & SIGBREAKF_CTRL_C)
            done = TRUE;
        if (got & (1L << changesig))
            draw_sign();
        if (got & (SIGBREAKF_CTRL_F | 1L << setsig))
            open_settings();
        while ((m = (CxMsg *)GetMsg(port))) {
            ULONG t = CxMsgType(m), id = CxMsgID(m);
            ReplyMsg((struct Message *)m);
            if (t == CXM_COMMAND)
                switch (id) {
                case CXCMD_DISABLE:
                    on = FALSE;
                    if (latin_now) go_to(cur);
                    ActivateCxObj(broker, FALSE);
                    break;
                case CXCMD_ENABLE: on = TRUE; ActivateCxObj(broker, TRUE); break;
                case CXCMD_APPEAR: open_sign(); open_settings(); break;
                case CXCMD_DISAPPEAR: close_settings(); close_sign(); break;    /* and Workbench can be closed */
                case CXCMD_KILL: done = TRUE; break;
                }
        }
        while (win && (r = RA_HandleInput(win, &code)) != WMHI_LASTMSG) {
            BOOL shut = FALSE;
            switch (r & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW: shut = TRUE; break;
            case WMHI_RAWKEY: shut = code == 0x45; break;
            case WMHI_GADGETUP:
                switch (r & WMHI_GADGETMASK) {
                case G_SAVE:   shut = save_settings(); break;
                case G_CANCEL: shut = TRUE; break;
                case G_QUIT:   set_autostart(FALSE); done = shut = TRUE; break;
                }
            }
            if (shut)
                close_settings();
        }
    }
out:
    if (broker) {
        struct Message *m;
        DeleteCxObjAll(broker);
        while ((m = GetMsg(port)))
            ReplyMsg(m);
    }
    close_settings();
    close_sign();
    if (rc == RETURN_OK) {              /* the system has the keymap itself again; ours stays as it is now */
        fill(lay[cur].map);
        if (AskKeyMapDefault() == &ours->node.kn_KeyMap)
            SetKeyMapDefault(lay[cur].map);
    }
    if (changesig >= 0) FreeSignal(changesig);
    if (setsig >= 0) FreeSignal(setsig);
    if (port) DeleteMsgPort(port);
    drop_port();
    return rc;
}
