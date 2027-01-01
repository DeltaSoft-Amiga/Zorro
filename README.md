# Zorro

A modern file manager and desktop for AmigaOS 3.2, written in C for the 68020 and up.

Zorro has one window with a list or icon view, tabs, an optional second pane and a sidebar with drives and bookmarks. Archives open like folders, and FTP, SFTP and SMB servers work like drives. It can run as an ordinary window on Workbench, or take over the Workbench desktop.

**[Download the latest version](https://github.com/DeltaSoft-Amiga/Zorro/releases/latest)**

> Zorro has been tested in emulation (68020, 68040 and CaffeineOS), not yet on a real Amiga or PiStorm. Reports from real hardware are very welcome in the [issues](https://github.com/DeltaSoft-Amiga/Zorro/issues).

## Features

**Files**
- List and icon views, split view, up to 12 tabs in each pane, several windows
- Shows every file, with or without a `.info` icon
- Copies, moves and deletes in the background
- Undo for the last ten moves, renames and moves to the Trashcan
- Renames many files at once, with numbering and find and replace
- Filters as you type, and searches subfolders by name or by the text in files
- Compares and synchronizes two folders
- Previews text, pictures, AmigaGuide files and the contents of archives, and shows small pictures in the icon view (through DataTypes)

**Archives and servers**
- Opens LhA, Zip, RAR, LZX, tar and other archives like folders (read-only), and makes `.lha` and `.zip`
- Mounts ADF and HDF images with a double-click (read-only)
- FTP, SFTP (passwords and OpenSSH keys) and SMB 2/3 for Windows, Samba and NAS; broken connections are made again
- File operations that wait for each other, with pause, order and a speed limit for the network
- Saved connections, and the names, users and keys of an OpenSSH `config` file
- Can save server passwords, encrypted

**Desktop**
- Shows your disks, left-out icons, AppIcons and the Tools menu, while Workbench keeps running behind it
- A Programs menu of your own, and a wallpaper chooser
- Icon themes from Linux: Adwaita, Mint-Y and Papirus are included, and others can be converted on the Amiga

**Control**
- Familiar shortcuts, right-click menus and a searchable list of all commands (Ctrl+Shift+P)
- Your own menu items for each file type
- An ARexx port and Shell commands (`zopen`, `zsel`, `zdel`, `zps`, `zdu`, `zweb`, `zreport`)

## Programs in the package

| Program | What it does |
|---|---|
| **ZorroMeter** | Desktop widgets: clock, CPU, memory, disks, network, weather |
| **ZorroNet** | Network settings for Roadshow, AmiTCP_NG and AmiNetXDuo; shows and tests other TCP/IP stacks |
| **ZorroClip** | Copy and paste in the text fields of other programs (not MUI or the Shell) |
| **ZorroDisk** | What takes up the room, floppy disks to ADF and back, new empty ADF files, duplicate files, checksums |
| **ZorroHistory** | The last 50 texts of the clipboard |
| **ZorroShot** | Screenshots as PNG or IFF ILBM |
| **ZorroKeys** | Switches the keyboard language |
| **ZorroReport** | Versions, processor, memory and screen of your Amiga, for a bug report |
| **ZorroTheme** | Converts Linux icon themes |
| **ZorroUpdate** | Installs new versions from GitHub, checked against a signed list |

The full package also has [Tachyon](https://github.com/FreeMEM/tachyon), a web browser by FreeMEM, in [our version](https://github.com/DeltaSoft-Amiga/tachyon-zorro). It is a beta, and needs MUI (also in the full package, and shareware), an FPU, a fast processor and some tens of MB of memory.

Two programs of others can be installed with it, unchanged, and open from Zorro's **Tools** menu. ZorroUpdate brings their new versions from their own repositories:

- [AmiPart](https://github.com/ChuckyGang/AmiPart) by John Hertell (MIT): partitions of hard disks. It is in the full package. It can erase disks, so the installer does not choose it by itself.
- [iGame](https://github.com/MrZammler/iGame) by Emmanuel Vasilakis and others (GPL 3): a list of your WHDLoad games. It needs MUI, and two MUI classes that are fetched with it. Its makers want it from their own page only, so the installer and ZorroUpdate fetch it from there.

## Requirements

- AmigaOS 3.2 or newer with its ReAction classes, or CaffeineOS
- 68020 or better
- 4 MB of Fast memory (1 MB is the minimum: the desktop and one window)

Some features need more. Zorro tells you when something is missing and where to get it.

| For | You need |
|---|---|
| FTP, SFTP, SMB | A TCP/IP stack, such as Roadshow, AmiTCP or Miami |
| SFTP, ZorroUpdate | AmiSSL 5 (in the full package) |
| Opening archives | `xadmaster.library` 12+ (Aminet: `util/arc/xadmaster`) |
| Making `.lha` archives | `C:LhA` (Aminet: `util/arc/lha`) |
| Making `.zip` archives | `C:Zip` (in the full package) |
| ADF and HDF images | DAControl (part of AmigaOS 3.2) |

## Installation

1. Download a package from the [releases](https://github.com/DeltaSoft-Amiga/Zorro/releases/latest):
   - `Zorro-<version>.lha` has everything, including Tachyon, MUI, AmiSSL, Zip, AmiPart and fonts for other alphabets.
   - `Zorro-<version>-small.lha` leaves those six out.
2. Unpack it on the Amiga, for example `LhA x Zorro-1.85.lha RAM:`
3. Double-click **Install-Zorro**. It asks whether Zorro should start as the desktop, as a window, or not at all.

On **CaffeineOS**, use **Install-on-CaffeineOS** instead. It puts Zorro in the place of Directory Opus Magellan, and you can switch back from the Programs menu.

To update later, choose **Tools > Check for New Version...**. Zorro does not go online to look for updates unless you ask, or switch on the weekly check.

## First steps

| Key | Action |
|---|---|
| F3 | Split view |
| Ctrl+T | New tab |
| Ctrl+F | Filter and search |
| Ctrl+K | Connect to a server |
| Ctrl+P | Preview |
| Ctrl+Z | Undo |
| Ctrl+Shift+P | All commands |
| Help | The manual |

The full manual is `Zorro.guide`, in the package and in [`dist/`](dist/Zorro.guide).

## Speed

Seconds to open a folder, measured with Zorro 1.6 on an emulated A1200 (68020 at 14 MHz, 64 MB Fast memory, AmigaOS 3.2), in icon view:

| Folder | Workbench | Zorro, new window | Zorro, same window |
|---|---|---|---|
| Prefs (few files) | 2.1 | 3.1 | 1.3 |
| C (73 commands) | 6.2 | 2.6 | 0.8 |
| 100 files with icons | 11.2 | 3.2 | 1.4 |

Workbench opens a new window on a small folder faster; Zorro is ahead as folders grow. The method and the other results are in [`docs/COMPARISON.md`](docs/COMPARISON.md) (in Greek).

## Building

Zorro is cross-compiled on Linux. You need:

- [bebbo's amiga-gcc](https://codeberg.org/bebbo/amiga-gcc) with NDK 3.2, in `~/opt/amiga`
- the AmiSSL 5 SDK, in `~/Amiga/third_party/amissl-sdk` (so that `AmiSSL/Developer` is inside it)
- the sources of [libssh2](https://libssh2.org) 1.11.1 and [libsmb2](https://github.com/sahlberg/libsmb2) 7.0.0, in `~/Amiga/third_party/libssh2-1.11.1` and `~/Amiga/third_party/libsmb2-7.0.0`

```sh
tools/build-libssh2.sh    # once
tools/build-libsmb2.sh    # once; applies Zorro's patches to libsmb2
make
```

For other locations, set `PREFIX` (for `make`), `CC` and `AR` (for the two scripts), `AMISSL_SDK`, `LIBSSH2_SRC` and `LIBSMB2_SRC`; the defaults are at the top of the [`Makefile`](Makefile) and of the scripts. The design and development notes in [`docs/`](docs) are mostly in Greek.

## Reporting a problem

Open an [issue](https://github.com/DeltaSoft-Amiga/Zorro/issues) with your Zorro version, your AmigaOS version, the processor and memory (or emulator), and the steps that lead to the problem.

## Licences

Zorro's own source is under the [MIT licence](LICENSE).

The code of others that it uses keeps its own licence: libssh2 (BSD), libsmb2 and the XAD header file (LGPL 2.1), zlib, XZ Embedded, bzip2, NanoSVG and stb_truetype. The icon themes, fonts, MUI, AmiSSL, Zip, Tachyon and AmiPart keep their own licences. The licence texts are in the package, in `Licences` and next to the themes.
