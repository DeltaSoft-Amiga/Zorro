# Raw results, 1 January 2027

These are the measurements behind the section of 1.1.2027 in `docs/BENCHMARK.md`.

- **Setup:** Zorro 1.81 on FS-UAE: an A4000 with a 68040 and JIT, Kickstart 3.1 (40.68), uaegfx at 1280x720.
- **Host:** idle (load < 4).

| File | Made by | Contents |
|---|---|---|
| `boot.json` | `../boot.py` | 5 boots per system |
| `copy.json` | `../cpbench.py` | median (`shell`, `desk`) and every run (`raw`) per set |

**boot.json**

All times are host seconds from the start of FS-UAE.

| Field | Meaning |
|---|---|
| `marks.s0` | first line of the Startup-Sequence, twice when the ROM update reboots the machine |
| `marks.s1` | just before the desktop starts |
| `marks.ready` | the desktop answers ARexx |
| `still` | the screen stops changing |

**copy.json**

Each value is in seconds. `desk` includes the fixed overhead that the `empty` set measures: the Workbench drag or the ARexx command. `docs/BENCHMARK.md` subtracts it.

| Set | Contents |
|---|---|
| `small` | 10,000 files, 10 MB, in 10 drawers |
| `tree` | 1,800 files, 77 MB, in 60 drawers |
| `big` | 1 file of 64 MB |
| `empty` | nothing: measures only the fixed overhead |
