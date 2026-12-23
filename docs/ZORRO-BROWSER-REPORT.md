# ZORRO DESKTOP — ARCHITECTURE & BROWSER INTEGRATION REPORT

Date: 23 December 2026. Source examined: Zorro 1.2, commit `7cdce72`
(github.com/DeltaSoft-Amiga/Zorro). No source code was changed for this report.

How statements are marked:

- **[IMPL]** exists in the source today, with a file reference.
- **[NONE]** does not exist in Zorro today.
- **[PROP]** a proposal of this report.
- **[EXT]** comes from outside the repository (another project's own
  documentation or press); not tested by us unless stated.

Line numbers refer to the commit above.

---

## 1. Executive summary

1. Zorro is **not a GUI framework and has no SDK**. It is a set of separate
   68k programs in C (about 33,500 lines including headers and small bundled
   helpers): a file manager that is also the desktop, a network tool, a meter,
   an icon theme converter and five Shell commands. They share a look and some
   habits, but almost no code: the only shared source is `src/net/stack.h`
   (ZorroNet and ZorroMeter).
2. The GUI is **ReAction plus a few own BOOPSI classes**. A browser window that
   uses ReAction and the screen's own pens and font will look native. No new
   framework is needed. A complete example (section 6.8) was compiled and run.
3. The browser should be a **separate program**, `ZorroBrowser`, not a module of
   Zorro: AmigaOS 3.2 has no memory protection, and a page engine is the most
   crash-prone part of the whole system. Integration goes through standard
   AmigaOS means (icons, AppWindow, ARexx, clipboard.device), most of which
   already work with Zorro without any change to it.
4. Zorro has TCP, DNS, FTP, SFTP and SMB. It has **no HTTPS client, no general
   HTTP client, no download manager, no cookies, no cache and no system
   clipboard support**. AmiSSL is used only for the encryption inside SFTP.
5. **Writing our own HTML, CSS and JavaScript engines is the wrong plan.** A
   JavaScript engine alone is tens of thousands of lines and exists, under the
   MIT licence, already running on 68k.
6. **The proposal overlooks an existing project.** Tachyon [EXT]
   (github.com/FreeMEM/tachyon, MIT licence, active in December 2026) is a
   native 68k browser with HTML5, modern CSS, JavaScript (QuickJS), HTTPS
   through AmiSSL 5, and YouTube playback. By its source, YouTube is fetched
   directly from YouTube, with no helper server. It uses MUI and its own
   language, Dash, so it is not a Zorro program, but it answers the question
   "is this possible?" and must be evaluated before any engine work starts.
7. Recommendation: first run Tachyon on the target machine and make Zorro and it
   work together (days, not months). Only then decide whether a separate
   ReAction browser in C is still wanted; if it is, build it from existing
   engines, in the stages of section 10.

---

## 2. Existing Zorro architecture

### 2.1 Language, compiler, build [IMPL]

| Item | Value | Reference |
|---|---|---|
| Language | C (GNU dialect); a few inline 68k assembler stubs | `src/wbpatch.c:40` |
| Compiler | bebbo's m68k-amigaos-gcc 6.5.0b, cross-compiled on Linux | `Makefile` |
| C library | libnix (`-noixemul`), plus `-lamiga -lm` | `Makefile` |
| CPU / flags | `-O2 -m68020 -noixemul -fomit-frame-pointer` | `Makefile` |
| Headers | NDK 3.2, AmiSSL 5 SDK (only for `sftp.c`, `zssl.c`) | `Makefile` |
| FPU | not needed | `docs/DESIGN.md` |
| OS | refuses to start below intuition.library 47 (OS 3.2) | `src/main.c:292` |
| External code | libssh2 1.11.1, libsmb2 7.0.0; zlib, bzip2, xz-embedded, nanosvg in ZorroTheme | `Makefile` |

`make -j8` builds everything. `make EXTRA=-DZDEBUG` adds a debug log.

### 2.2 Programs [IMPL]

| Program | Size | Main source | Purpose |
|---|---|---|---|
| `Zorro` | 839 KB | `src/*.c` (35 files) | file manager and, with `DESKTOP`, the desktop |
| `ZorroNet` | 77 KB | `src/net/zorronet.c` | network settings, test, speed test |
| `ZorroMeter` | 124 KB | `src/meter/zmeter.c` | clock, weather, CPU, memory, network |
| `ZorroTheme` | 232 KB | `src/ztheme/` | converts Linux icon themes |
| `zopen zsel zdel zps zdu` | small | `src/zcmd/` | Shell commands |

### 2.3 Directories [IMPL]

```
src/            the file manager and desktop
src/net/        ZorroNet; stack.h identifies the TCP/IP stack
src/meter/      ZorroMeter
src/ztheme/     ZorroTheme, with third-party decoders in ext/
src/zcmd/       Shell commands, sharing zcmd.h
third_party/    our patches and config for libssh2 and libsmb2
tools/          build, release and test tools
docs/           DESIGN, ROADMAP, BENCHMARK, ZORRO-SHELL, PROGRESS
release/        files of the distribution archive
```

### 2.4 Main modules of `Zorro` [IMPL]

| Module | Job |
|---|---|
| `main.c` | startup, main loop, 100 ms tick, single-instance port |
| `gui.c` | file manager windows, menus, toolbar, keyboard, dialogs |
| `pane.c`, `dir.c`, `tabs.c`, `session.c` | pane, directory reading, tabs, restoring windows |
| `grid.c`, `tabbar.c`, `dnd.c`, `places.c` | own or customised gadgets |
| `ctxmenu.c` | right-click menus |
| `icons.c`, `icons16.c`, `theme.c` | built-in icons, icon themes |
| `desktop.c`, `wallpaper.c`, `wbpatch.c` | desktop window, wallpaper, AppIcons |
| `fileops.c`, `sync.c`, `rename.c`, `archive.c` | file work |
| `net.c`, `sftp.c`, `smb.c`, `zssl.c` | remote files |
| `find.c`, `search.c` | search |
| `openwith.c` | user-defined commands by file type |
| `arexx.c` | ARexx port `ZORRO` |
| `prefs.c`, `util.c`, `deps.c` | settings, helpers, missing-software messages |

### 2.5 Entry point and main loop [IMPL]

`int main(void)` is at `src/main.c:286`. Order of work:

1. Check the OS version and read the arguments, from Shell or Workbench
   (`start_path`, `src/main.c:255`).
2. If a Zorro desktop already runs, hand the folder to it through the public
   port `ZORRO.DESKTOP` and exit (`forward_to_desktop`, `src/main.c:196`).
3. Load settings and theme, open timer, screen lock, desktop, ARexx, windows.
4. One `Wait()` on all signal sources: windows, file notification, timer, ARexx,
   worker, desktop, forwarding port, AppIcons (`src/main.c:350-410`).
5. While lazy work is waiting (icons, file types) the loop does not sleep: it
   calls `idle_all()` in slices of about 30 ms (`IDLE_MS`, `src/zorro.h:254`)
   and looks at the signals between slices.

Point 5 is the pattern a browser needs for layout, style and script work.

The stack is raised to 64 KB inside the program (`src/main.c:37-39`), so a
plain `Run` works. ReAction with nested layouts needs this.

### 2.6 How applications are launched and managed [IMPL]

- Programs start as Workbench would start them: `OpenWorkbenchObjectA()`
  (`src/pane.c:1293`, `src/desktop.c:792`), or as Shell commands with
  `SystemTags()` (`src/desktop.c:1177`, `src/openwith.c:403`).
- After that **Zorro does not manage them**. There is no process list, no task
  bar, no application registry and no lifecycle control [NONE]. The project's
  roadmap puts an Application Manager explicitly out of scope
  (`docs/ROADMAP.md:8`).
- `ZorroNet` and `ZorroMeter` keep themselves to one instance with a public
  port; a second ZorroNet signals the first to come to the front
  (`src/net/zorronet.c:2152-2166`).

### 2.7 Configuration [IMPL]

- `ENVARC:Zorro/Zorro.prefs`, plain `Key=Value` lines, copied to `ENV:`
  (`src/prefs.c`).
- `ENVARC:Zorro/OpenWith`, sections and commands (`src/openwith.c:45`), plus
  bookmarks, session and SSH host keys in the same drawer.
- `ENVARC:ZorroNet/` for ZorroNet; tool types for ZorroMeter and startup.
- `safe_write()` (`src/util.c:252`) writes to a second file and renames it, so a
  crash never leaves half a settings file. The browser should do the same.

---

## 3. GUI framework and design system

### 3.1 What the GUI is made of [IMPL]

**ReAction** (window.class, layout.gadget, button, string, listbrowser,
scroller, chooser, integer, label, space) for the file manager, ZorroNet and
the dialogs. **Own BOOPSI classes** where ReAction was not enough:

| Class | File | Why it exists |
|---|---|---|
| icon grid | `src/grid.c:284`, `:440` | no ReAction gadget shows icons freely |
| tab bar | `src/tabbar.c:307` | clicktab.gadget cannot say which tab is under the pointer and, per the note in the file, loses memory on label changes |
| draggable list | `src/dnd.c:364` | subclass of listbrowser.gadget |
| `zicon` image | `src/icons.c:272` | 16×16 icons in buttons |

**Plain Intuition windows** for the desktop (`src/desktop.c:1847`), the context
menus (`src/ctxmenu.c:221`) and ZorroMeter (`src/meter/zmeter.c:2474`).

There is **no common window API** [NONE]. Each program creates its own window
objects with the standard ReAction macros.

### 3.2 Creating a window [IMPL]

The file manager's window is built in `gui_new_window()`
(`src/gui.c:950`; the object starts at line 1034). Shortened:

```c
zwinobj = WindowObject,
    WA_PubScreen, (ULONG)zscr,
    WA_IDCMP, IDCMP_RAWKEY | IDCMP_MENUPICK | IDCMP_GADGETUP | ...,
    WINDOW_IconifyGadget, TRUE,
    WINDOW_AppPort, (ULONG)G->appport,     /* needed for iconify */
    WINDOW_MenuStrip, (ULONG)G->menus,
    WINDOW_GadgetHelp, TRUE,
    WINDOW_HintInfo, (ULONG)hints,         /* tooltips */
    WINDOW_ParentGroup, G->root = VLayoutObject, ...
```

Layout, top to bottom: toolbar with location field, then sidebar and panes, then
status bar. A browser window has the same structure.

### 3.3 Events [IMPL]

- `gui_sigmask()` (`src/gui.c:1265`) collects `WINDOW_SigMask` of all windows.
- `gui_input()` (`src/gui.c:1282`) calls `RA_HandleInput()` until
  `WMHI_LASTMSG` and passes each result to `gui_handle()` (`src/gui.c:2812`).
- `gui_rawkey()` (`src/gui.c:1908`) handles the keyboard; `wheel_scroll()`
  (`src/gui.c:2117`) the mouse wheel.
- Menus, keys, toolbar and ARexx all end in one function,
  `gui_command(ULONG cmd)` (`src/gui.c:1689`), with ids from `src/cmd.h`. This is
  a good pattern to copy: every action is scriptable for free.

**Rule for own gadget classes.** Input methods of a gadget run on the
input.device task. No disk access, no memory-heavy work, no scripts there. Zorro's
classes only record what happened and end with `GMR_VERIFY`; the main task does
the work on `GADGETUP` (`src/tabbar.c:10-13`, `src/grid.c:363`). A page view
gadget must obey the same rule.

### 3.4 Several windows [IMPL]

Up to 8 file manager windows. Each has a `ZWinCtx` (`src/zorro.h:199`) in the
list `zwins`; `zcur` is the current one and macros such as `zwin`
(`src/zorro.h:217`) refer to it. This works, but it is hidden global state. A new
program should pass the window context as a parameter instead [PROP].

### 3.5 Resizing and redrawing [IMPL]

- layout.gadget places everything again on a size change.
- Changing the structure (split, view, tabs) removes and adds child layouts with
  `SetAttrs()` and then sends `WM_RETHINK` (`rebuild_panes`, `src/gui.c:830`).
- The desktop uses simple refresh and repaints itself.
- Single gadgets change with `SetGadgetAttrs()`, for example the status bar.

### 3.6 Controls [IMPL]

| Control | Implementation |
|---|---|
| Toolbar | `tool()`, `src/gui.c:412`: thin bevel, transparent, 16×16 image, `GA_RelVerify` |
| Address field | `StringObject` with `STRINGA_MaxChars`, `src/gui.c` toolbar block (line 1072) |
| Pull-down menus | GadTools `NewMenu` plus the user's commands, `make_menus()` `src/gui.c:262` |
| Context menus | `ctxmenu_run()`, `src/ctxmenu.h` |
| Lists | listbrowser.gadget with a render hook for icons |
| Text dialog | `gui_ask()`, `gui_ask_secret()`, `src/gui.c:3151` |
| Message | `gui_message()` (`EasyRequest`), `src/gui.c:710` |
| Short status text | `gui_flash()`, `src/gui.c:780` |
| File requester | ASL, for example `src/openwith.c:588` |
| Tooltips | `struct HintInfo` table |

`gui_ask()` runs its own `Wait()` loop, so the whole program stops while it is
open. That is fine for a file manager. In a browser it would also stop
downloads and other tabs, unless those run in their own process.

Context menus need only a table:

```c
static const CtxItem it[] = {
    { "Open Link",       NULL,     1, 0 },
    { "Copy Address",    "Ctrl+C", 2, 0 },
    { NULL,              NULL,     0, CTX_SEP },
    { "Save Picture...", NULL,     3, 0 },
};
ULONG picked = ctxmenu_run(win, screen_x, screen_y, it, 4);
```

### 3.7 Look [IMPL]

Zorro deliberately has **no fixed colour scheme for windows**. It follows the
user's Workbench.

| Element | Rule | Reference |
|---|---|---|
| Window colours | the screen's `DrawInfo` pens (`BACKGROUNDPEN`, `TEXTPEN`, `FILLPEN`, `FILLTEXTPEN`, `SHINEPEN`, `SHADOWPEN`) | `src/gui.c:487` |
| Active pane header | `FILLPEN` / `FILLTEXTPEN`, bold, with a `»` | `src/gui.c:495` |
| Menu colours | `BARBLOCKPEN`, `BARDETAILPEN`, highlight `FILLPEN` | `src/ctxmenu.c:210` |
| Menu spacing | 8 px left and right, 2 px above and below, 6 px separator, 24 px before the shortcut, 3 levels at most | `src/ctxmenu.c:29-35` |
| Fonts | the screen font; the desktop's icon text uses the Workbench icon font from `Font.prefs` | `src/tabbar.c:138`, `src/desktop.c:364` |
| Borders, scroll bars | whatever ReAction and Intuition draw; no own frames | |
| Toolbar icons | 16×16, 8 lines high on screens under 350 lines (`zcompact`) | `src/zorro.h:194` |
| Icon grid | 48 px at 100 %, zoom 50–200 %; cell width `44 + 48 × zoom` | `src/grid.c:47` |
| Status bar | read-only button, left-aligned, no bevel | `src/gui.c:1104` |
| Wallpaper | the user's `WBPattern.prefs`, through DataTypes | `src/desktop.c:317` |
| Shortcuts | modern: Ctrl+C/X/V, Ctrl+L, Ctrl+T, Alt+Left, F5 | `docs/DESIGN.md` |
| Language | English only | |

The **only fixed palette** is the 18 colours of the built-in icons
(`src/icons16.c:4`), matched to the screen with `ObtainBestPen()`
(`src/icons.c:257`):

```
000000 3A3E46 FBFBFC D4D7DD 4A90D9 2F6DB5 86BCEF 4CAF50 F59E2B
E0433C 9C5CD4 F6C93A 26A69A A8743E 223A5E 8E939C 23262B C98E4E
```

### 3.8 Icons and assets [IMPL]

- Built-in icons are run-length data generated by `tools/mkicons.py`. They work
  from 8 colours up and need no files.
- Icon themes are drawers in `PROGDIR:Themes/` with freedesktop names
  (`folder`, `text-html`, ...), 48 px and 16 px, loaded with `GetIconTags()`
  (`src/theme.c`). `text-html` is already in the list of names.
- The theme functions are internal to Zorro. Another program can read the same
  drawer, but has to find out where Zorro is installed.

### 3.9 How a new application gets the style

1. Lock the default public screen; open the window there.
2. Use ReAction, the screen font and the `DrawInfo` pens. No own colours for
   window parts.
3. Toolbar on top, status bar at the bottom, tooltips on every button.
4. Iconify with `WINDOW_AppPort`. The Zorro desktop then shows the icon.
5. One command function for menu, keys, toolbar and ARexx.
6. Test at 640×256 with 8 colours as well as on RTG.

---

## 4. Application development interfaces and desktop integration

| Subject | State | Detail |
|---|---|---|
| Workbench | [IMPL] | Zorro lies over Workbench with a backdrop window; Workbench stays loaded and does the starting |
| OS 3.2 | [IMPL] | needs V47 ReAction classes, icon and workbench libraries |
| Intuition / ReAction | [IMPL] | section 3 |
| AmigaDOS | [IMPL] | `ExAll`, `StartNotify`, `SystemTags` |
| System clipboard | **[NONE]** | the "clipboard" in Zorro is a private list of file paths (`src/fileops.c:44-120`); clipboard.device is not used |
| Drag and drop out | [IMPL] | files dragged from Zorro onto another program's AppWindow or AppIcon arrive as a normal `AppMessage` (`wbp_send`, `src/wbpatch.c:372`; `src/gui.c:2776`) |
| Drag and drop in | [IMPL] | between Zorro's own windows and the desktop |
| AppIcons, Tools menu | [IMPL] | `src/wbpatch.c` patches six workbench.library functions and shows other programs' AppIcons on the Zorro desktop |
| Notifications | **[NONE]** | no message service for other programs; an ARexx `NOTIFY` command is only an idea in `docs/ZORRO-SHELL.md` |
| Application registration | **[NONE]** | file types are bound to programs by Workbench default tools and Zorro's `OpenWith` file |
| Inter-application communication | [IMPL] | ARexx |

### ARexx port `ZORRO` [IMPL]

The table is at `src/arexx.c:296`. Useful for a browser:

```rexx
ADDRESS ZORRO
'GO "Work:Downloads"'      /* show a folder                        */
'SELECT "file.lha"'        /* mark a file in it                    */
'CMD NEWWINDOW'            /* any command by name, src/arexx.c:35  */
```

A browser can thus already offer "Show in Zorro" for a finished download. The
other direction (Zorro opens a link in the browser) needs no code in Zorro
either: a rule in the `OpenWith` file is enough.

```
[#?.(html|htm)]
Open in Browser = WB Work:ZorroBrowser/ZorroBrowser
```

---

## 5. System and networking services

| Service | State | Reference |
|---|---|---|
| TCP/IP | [IMPL] any stack with bsdsocket.library 4+ | `src/net.c` |
| Library base per task | [IMPL] `zsock_open/base/close`, at most 4 tasks | `src/net.c:34-78` |
| DNS | [IMPL] `gethostbyname()`, **blocking** | `src/net.c:283` |
| Connect with timeout | [IMPL] non-blocking connect, 20 s | `src/net.c:245` |
| IPv6 | [NONE] | all addresses are `AF_INET` |
| HTTP | only two small private uses: weather in ZorroMeter, and test and speed test in ZorroNet | `src/meter/zmeter.c:752`, `src/net/zorronet.c:1776-1926` |
| HTTPS / TLS | **[NONE]** | no `SSL_connect` anywhere |
| AmiSSL | [IMPL] opened per task on demand, used by libssh2 for SFTP cryptography only | `src/zssl.c:64` |
| Certificate checks | **[NONE]** | nothing to check yet |
| Redirects, chunked, gzip, keep-alive, cookies, cache, proxy | **[NONE]** | |
| FTP, SFTP, SMB | [IMPL] one interface over all three | `src/net.h` (`rem_*`) |
| Background file jobs | [IMPL] process "Zorro Worker", one job at a time | `src/fileops.c:985` |
| Background search | [IMPL] process "Zorro Search" | `src/find.c:397` |
| Timers | [IMPL] one timer.device request, 100 ms, for the whole program | `src/main.c:49-73` |
| Download manager | **[NONE]** | FTP, SFTP and SMB transfers use the file worker: progress and abort, no queue, no resume |

ZorroMeter's `http_get()` is HTTP/1.0 into a fixed buffer, accepts only status
200 and does not follow redirects. It is right for a weather text and **must not**
be the base of a browser's network layer.

A socket belongs to the task that opened it. To give one to another process,
bsdsocket.library's `ReleaseSocket()` and `ObtainSocket()` are needed; Zorro does
not use them.

---

## 6. Development information

### 6.1 Reusable APIs

There are no public ones except the ARexx port. Internal functions that could
be taken out are listed in section 7.

### 6.2 Structure, start and end

Every Zorro program is one executable: check versions, open what is missing,
lock the screen, build the window, loop on `Wait()`, free everything in reverse
order at one exit label (`out:` in `src/main.c`).

### 6.3 Memory

- Exec only: `AllocVec`/`FreeVec` for single blocks and `CreatePool` per listing,
  freed in one call (`src/dir.c:296`). For a browser: one pool per document.
- Every allocation is checked. There is no garbage collection and no protection.
- Pool memory must be freed by the owner; pools are not safe between tasks
  without a semaphore.

### 6.4 Errors

`BOOL` or `NULL` results, an error text buffer (`char *err, ULONG errlen`) for
network code, `gui_message()` for the user, and `deps.c` for missing software: it
says what is missing, what for and where to get it. AmiSSL and the TCP/IP stack
are already covered there.

### 6.5 Files and settings

dos.library directly, `safe_read()`/`safe_write()`, `ENV:` and `ENVARC:`. Paths
are at most 512 bytes (`ZPATH_MAX`): too short for web addresses, which need a
separate limit.

### 6.6 Building a new program

Copy the `ZorroNet` rule in the `Makefile`: one source file, one command. By hand:

```sh
m68k-amigaos-gcc -O2 -m68020 -noixemul -fomit-frame-pointer -Wall \
    -Wno-pointer-sign -o zhello zhello.c -noixemul -s -lamiga -lm
```

### 6.7 Traps we have already met

- **`sprintf()` from amiga.lib does not return the length.** With `-lamiga` it is
  easy to link that one. Use `snprintf()`.
- `__stack` alone does nothing with libnix; `__stkinit` must be referenced too.
- window.class cannot iconify without `WINDOW_AppPort`.
- Render hooks and gadget classes may run on input.device: no disk access.
- `GetAttr(STRINGA_TextVal)` returns the gadget's own buffer. Copy it.

### 6.8 Minimal Zorro-style application

Compiled without warnings (16 KB) and run on OS 3.2 (Kickstart 47.7) in FS-UAE,
together with the Zorro desktop. Checked: it opens, typing and Return work, the
tooltip appears, and iconifying puts its icon on the Zorro desktop. The Open
button, reopening from the icon and closing were not tried.

```c
/* zhello.c - a minimal program with the look and habits of the Zorro tools */
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/string.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/string.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <stdio.h>

static const char ver[] __attribute__((used)) = "$VER: ZHello 0.1 (23.12.2026)";

/* ReAction needs more than the 4 KB "Run" gives (src/main.c:34) */
extern void __stkinit(void);
void *__stkinit_ref = __stkinit;
unsigned long __stack = 65536;

struct Library *WindowBase, *LayoutBase, *ButtonBase, *StringBase;

enum { G_URL = 1, G_GO, G_STATUS };
static struct HintInfo hints[] = {
    { G_URL, -1, (STRPTR)"Type an address and press Return", 0 },
    { G_GO, -1, (STRPTR)"Open the address", 0 },
    { -1, -1, NULL, 0 }
};

int main(void)
{
    struct Screen *scr = NULL;
    struct MsgPort *port = NULL;
    struct Window *w;
    Object *win = NULL, *url = NULL, *status = NULL;
    static char msg[200];
    int rc = 20;

    if (((struct Library *)IntuitionBase)->lib_Version < 47)
        return 20;
    WindowBase = OpenLibrary((STRPTR)"window.class", 47);
    LayoutBase = OpenLibrary((STRPTR)"gadgets/layout.gadget", 47);
    ButtonBase = OpenLibrary((STRPTR)"gadgets/button.gadget", 47);
    StringBase = OpenLibrary((STRPTR)"gadgets/string.gadget", 47);
    if (!WindowBase || !LayoutBase || !ButtonBase || !StringBase)
        goto out;
    if (!(scr = LockPubScreen(NULL)) || !(port = CreateMsgPort()))
        goto out;

    win = WindowObject,
        WA_Title, (ULONG)"ZHello",
        WA_ScreenTitle, (ULONG)"ZHello 0.1",
        WA_PubScreen, (ULONG)scr,
        WA_InnerWidth, 420, WA_InnerHeight, 80,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_SizeGadget, TRUE,
        WA_CloseGadget, TRUE, WA_Activate, TRUE,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_NEWSIZE | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_IconifyGadget, TRUE, WINDOW_AppPort, (ULONG)port,
        WINDOW_GadgetHelp, TRUE, WINDOW_HintInfo, (ULONG)hints,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_SpaceInner, FALSE,
                LAYOUT_AddChild, url = StringObject, GA_ID, G_URL, GA_RelVerify, TRUE,
                    STRINGA_MaxChars, 1023, End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_GO, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Open", End,
                CHILD_WeightedWidth, 0,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, status = ButtonObject, GA_ID, G_STATUS, GA_ReadOnly, TRUE,
                GA_Text, (ULONG)"Ready.", BUTTON_BevelStyle, BVS_NONE,
                BUTTON_Justification, BCJ_LEFT, End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (win && (w = RA_OpenWindow(win))) {
        BOOL done = FALSE;
        rc = 0;
        while (!done) {
            ULONG sig = 0, r;
            UWORD code;
            GetAttr(WINDOW_SigMask, win, &sig);
            if (Wait(sig | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
                break;
            while ((r = RA_HandleInput(win, &code)) != WMHI_LASTMSG)
                switch (r & WMHI_CLASSMASK) {
                case WMHI_CLOSEWINDOW: done = TRUE; break;
                case WMHI_ICONIFY:     RA_Iconify(win); w = NULL; break;
                case WMHI_UNICONIFY:   w = RA_OpenWindow(win); break;
                case WMHI_GADGETUP: {
                    STRPTR t = NULL;
                    GetAttr(STRINGA_TextVal, url, (ULONG *)&t);
                    snprintf(msg, sizeof(msg), "You typed: %s", t ? (char *)t : "");
                    if (w)
                        SetGadgetAttrs((struct Gadget *)status, w, NULL, GA_Text, (ULONG)msg, TAG_DONE);
                    break;
                }
                }
        }
    }
out:
    if (win) DisposeObject(win);
    if (port) DeleteMsgPort(port);
    if (scr) UnlockPubScreen(NULL, scr);
    if (StringBase) CloseLibrary(StringBase);
    if (ButtonBase) CloseLibrary(ButtonBase);
    if (LayoutBase) CloseLibrary(LayoutBase);
    if (WindowBase) CloseLibrary(WindowBase);
    return rc;
}
```

---

## 7. Recommended reusable components

"Coupling" is what ties the code to the file manager today.

| Component | Reuse | Coupling and work needed |
|---|---|---|
| Window recipe (6.8) | copy | none |
| `ctxmenu.c/.h` | **yes, first choice** | uses the globals `zscr`, `zdri`, `zcompact`: pass them in |
| `tabbar.c` | after changes | reads tabs directly from a `Pane`; needs a neutral list of labels |
| `icons.c` + `icons16.c` | yes | separate the 16×16 drawing from the file kinds; add stop, download, bookmark, lock |
| `safe_write`, `safe_read`, `xstrlcpy`, `fmt_size`, `fmt_date` | yes | none worth mentioning |
| `net_connect`, `wait_sock` | yes | fixed 20 s timeout; blocking DNS |
| `zsock_*`, `zssl_*` | **after a fix** | see 8.2; raise the limit of 4 tasks |
| `gui_ask`, `gui_message` | yes | uses `zwin`; blocks the caller |
| `deps.c` | pattern | table is Zorro's own |
| `openwith.c`, `preview.c`, `fileops.c`, `grid.c`, `places.c` | no | too tied to the file manager; use ARexx or copy the idea |
| `http_get` (ZorroMeter) | **no** | see section 5 |

[PROP] Put the "yes" rows into a small **static** library, `zkit`, only when the
second program really uses them. A shared `.library` would bring version
problems for a few KB saved.

---

## 8. Identified limitations and risks

### 8.1 The web itself (largest risk)

- **Google Search** has required JavaScript since January 2025 [EXT,
  TechCrunch and Google's statement there]. So the first priority of the proposal
  needs a modern JavaScript engine and DOM from the start. Google may also show
  bot checks to unusual browsers, and we cannot influence that.
- **YouTube** as a web page is a very large JavaScript application and expects
  Media Source Extensions. Running that page on 68k is not realistic. What is
  realistic is what Tachyon does [EXT, read in its source, `lib/youtube.dash`]:
  ask YouTube's player interface for the one combined 360p MP4 (format 18, H.264
  and AAC) and play it. That interface is not public and changes without notice;
  this needs constant repair, and YouTube's terms of service should be read
  before shipping it.
- Yet another engine means years of work. Tachyon has about 42,000 lines of its
  own Dash code **besides** QuickJS and the other libraries.

### 8.2 Findings in Zorro's code that matter here

1. **Race in `zsock_open()`** (`src/net.c:44`): it picks a free slot, calls
   `OpenLibrary()`, which may switch tasks, and only then marks the slot as taken.
   Two tasks opening at the same moment could get the same slot.
   `zssl_open()` has the same pattern. Unlikely in Zorro with two or three
   tasks, but likely in a browser with several fetchers. Found by reading, not
   seen in practice.
2. Four network tasks at most (`MAXTASKS`).
3. `gethostbyname()` blocks its task for as long as the stack wants.
4. Zorro runs one file job at a time (`job_start`, `src/fileops.c:985`), so its worker
   cannot serve as a download queue.
5. Pictures in the preview are decoded by DataTypes on the main task. A page with
   30 pictures would freeze the window that way.

### 8.3 Platform

- **No memory protection.** A bug in a page engine can take down the machine, not
  only the browser. A separate process does not change this; it only makes
  clean-up easier.
- **Exec memory fragments.** Long sessions with many small allocations are
  dangerous; pools per document are mandatory.
- **Latin-1.** Zorro and the OS fonts have no Unicode. Greek, Cyrillic and most
  symbols of the web need own font handling with outline fonts.
- **Entropy and certificates.** TLS needs good random numbers and an up-to-date
  set of CA certificates, and the Amiga's clock must be right. How AmiSSL gathers
  entropy on Emu68 was not examined.

### 8.4 PiStorm

- The CPU is fast: Emu68's author reports about 800 MIPS for early versions, and
  the project gives up to 1 MIPS per MHz [EXT]. One 68k CPU is visible to AmigaOS,
  so nothing runs in parallel.
- Chip RAM and the original bus stay slow. Everything must be drawn in Fast RAM
  and copied to an RTG screen once.
- We have **no measurements of Zorro on a real PiStorm**. All tests so far were
  made in FS-UAE.
- For comparison [EXT, Tachyon's README]: in a 68040 JIT emulation a real web site
  took about 23 s to load fully and used 29–39 MB, mostly pictures. It states that
  modern pages with JavaScript need tens of MB.

### 8.5 Legal

- **Zorro has no licence file.** Before other code is combined with it, or others
  contribute, this must be decided.
- libsmb2 is LGPL 2.1. QuickJS, Hubbub and libcss are MIT. NetSurf's core is
  GPL 2, so a browser built on it must be GPL as well.

---

## 9. Own proposed improvements

### 9.1 Challenges to the proposal

| Proposal | Our view |
|---|---|
| Own HTML/CSS/JavaScript engine | **No** for JavaScript and the HTML parser: use QuickJS and Hubbub. Own work belongs in layout, drawing and the user interface, where the Amiga is special |
| Google Search and YouTube first | They are the two hardest targets. Start with static pages, then HTTPS and forms, then DuckDuckGo's HTML version, then Google. Treat YouTube as a video feature, not a page |
| Existing 68k browsers are not mentioned | Tachyon and NetSurf 3.11 for 68k (July 2025, needs AmiSSL 5.20) exist; compare first |
| Integrate into Zorro | Separate program, see 1.3 |
| A Zorro GUI framework | Not needed; ReAction is the framework |

### 9.2 The four possible ways

| Way | Work | Result |
|---|---|---|
| A. Everything from scratch | years | not recommended |
| B. ReAction shell in C with QuickJS, Hubbub, libcss and own layout | many months | a real Zorro browser, fully ours |
| C. NetSurf core with a new ReAction front end | months | solid HTML/CSS, weak JavaScript: Google unlikely; GPL |
| **D. Tachyon with Zorro integration** | days | works today as alpha; MUI look, not ReAction |

Recommended: **D now, then B only if D disappoints** in ways its author cannot or
will not fix. Tachyon is MIT, so its C parts (for example its 68k build of QuickJS)
can also be studied for B.

### 9.3 Services Zorro lacks and the browser would profit from [PROP]

1. **System clipboard**: text to and from clipboard.device in FTXT format, first
   in the browser, later also "copy path" in Zorro.
2. **`NOTIFY` in the ARexx port**, for "download finished". Zorro shows it with
   its existing `gui_flash()` or on the desktop.
3. **`COMMANDS` in the ARexx port**: a list of what the port understands.
4. **"Open With" by address**: a rule section for `http:` links, so any program can
   pass a link to the preferred browser.

### 9.4 SDK or not?

Not now. An SDK with a stable interface makes sense when several outside programs
want it. Today the useful steps are a short style guide (section 3.9), the example
(6.8) and later `zkit`.

### 9.5 Performance and memory rules [PROP]

- Draw into a Fast RAM buffer, copy only changed areas, scroll by copying.
- Work in slices of about 30 ms and look at input in between (2.5).
- One pool per document; a fixed limit for decoded pictures; throw away pictures
  that are off-screen first.
- Limit script time and script memory. QuickJS offers both
  (`JS_SetMemoryLimit`, `JS_SetInterruptHandler`).
- Unload tabs in the background: keep address, scroll position and form text.

---

## 10. Recommended next development steps

| Step | Content | Finished when |
|---|---|---|
| 0 | Run Tachyon on the real target machine; test Google, YouTube and ten everyday sites; note time and memory | a table of results exists; decision D or B |
| 1 | Zorro integration for the chosen browser: `OpenWith` rules, default tool, "Show in Zorro" | a double-click on `.html` opens it; a download is shown in Zorro |
| 2 | Decide Zorro's licence | licence file in the repository |

Only if way B is chosen:

| Step | Content | Finished when |
|---|---|---|
| 3 | Network process: HTTP/1.1, chunked, gzip, redirects, HTTPS with certificate check | 50 sites fetched; wrong certificates refused |
| 4 | ReAction window with page view, Hubbub, simple CSS, text and links | Aminet and plain Wikipedia pages readable |
| 5 | Pictures in a separate process, forms, cookies, history, bookmarks, downloads | DuckDuckGo HTML search works |
| 6 | QuickJS with DOM; flexbox | Google results usable |
| 7 | Tabs, unloading, preferences, ARexx port | a day of use without a restart |
| 8 | Video as a separate player process | 360p plays on the PiStorm |

Each step has to be useful alone. After step 5 there should be another decision
whether to go on.

---

## 11. Conclusion: proposed technical architecture [PROP]

This applies to way B. With way D, only the right-hand column (integration) is
needed.

```
 ZorroBrowser (one executable, own processes)           Zorro and AmigaOS
+----------------------------------------------+     +----------------------+
| Main process                                 |     | Zorro desktop        |
|  ReAction windows, tabs, menus, ARexx port ------->|  ARexx "ZORRO":      |
|  page view gadget (records input only)       |     |  GO, SELECT          |
|  DOM, style, layout, QuickJS, in 30 ms slices|<------- AppMessage (drop)  |
|  drawing: Fast RAM buffer -> window          |     |  AppIcon on desktop  |
+------^---------------^---------------^-------+     |  OpenWith rules      |
       | messages      | messages      | messages    +----------------------+
+------v------+ +------v------+ +------v-------+     | clipboard.device     |
| Network     | | Decoder     | | Downloads    |     | ASL, DataTypes       |
| HTTP, TLS,  | | PNG, JPEG,  | | to disk,     |     | bsdsocket.library    |
| cache,      | | WebP        | | resume       |     | AmiSSL 5             |
| cookies     | |             | |              |     +----------------------+
+-------------+ +-------------+ +--------------+
```

How each part of the browser fits:

| Part | Proposal | From Zorro |
|---|---|---|
| Native window | ReAction, as in 6.8 | recipe |
| Tabs | own tab bar | `tabbar.c`, made neutral |
| Address and navigation bar | toolbar with string gadget, Ctrl+L, Alt+Left/Right | pattern of `gui.c` |
| Bookmarks and history | own files in `ENVARC:ZorroBrowser/`, history size-limited | `safe_write`; not Zorro's folder bookmarks |
| Download manager | own process and window; "Show in Zorro" by ARexx | independent |
| Preferences | own ReAction window, `Key=Value` file | pattern of `prefs.c` |
| Context menus | link, picture, selection, page | `ctxmenu.c` |
| Pictures and documents | own decoders for the web formats; everything else through `OpenWorkbenchObject()` | launch pattern |
| Clipboard | clipboard.device, FTXT | nothing exists |
| File dialogs | ASL | pattern |
| Windows and screens | default public screen; a full-screen mode only for video | pattern |

Rules that hold it together:

1. **Only the main process touches windows, DOM and scripts.** The others get and
   return messages with memory blocks that change owner.
2. **Every process opens its own bsdsocket and AmiSSL base**, with the slot fix from
   8.2.
3. **The browser must run without Zorro**, and Zorro without the browser. All links
   between them are optional.
4. Nothing in Zorro has to change for steps 0 and 1.

---

## 12. What was not verified

- Nothing was measured on a real Amiga or PiStorm.
- Tachyon and NetSurf were **not run**. Statements about them come from their
  documentation, and for Tachyon's YouTube method from reading its source.
- Whether Google shows a bot check to a 68k browser is unknown.
- The current contents of YouTube's terms for such use were not examined.
- The race in 8.2 was found by reading, not reproduced.

## Sources outside the repository

- Tachyon: https://github.com/FreeMEM/tachyon and https://aminet.net/comm/www/Tachyon.readme
- NetSurf 3.11 for 68k: https://www.amiga-news.de/en/news/AN-2025-07-00087-EN.html
- Google Search and JavaScript: https://techcrunch.com/2025/01/17/google-begins-requiring-javascript-for-google-search
- PiStorm: https://pistorm.github.io/ and https://linuxjedi.co.uk/800mips-amiga-with-emu68-and-pistorm/
