# Licenses

This repository as a whole is distributed under the **GNU General Public License, version 2** ([LICENSE](LICENSE)), because the
firmware and the HAL are derived from GPLv2 code. Our own new files are Copyright (c) 2026 The winnt-pb1400 project contributors.

| Part | Origin | License |
|---|---|---|
| `arcfw/` | [Wack0/maciNTosh](https://github.com/Wack0/maciNTosh), changed. New: `source/pb.c`, `source/pbcard.c`, `source/pb.h`, `source/libgcc.c`, `loader/`, `pb1400.ld`, `pb1400.mk` | GPLv2, `arcfw/COPYING` |
| parts of `arcfw/` | baselibc, lib9660, Petit FatFs, printf, USB stack, `crtsavgpr.S`/`crtresxgpr.S` (GCC) | their own licenses, stated in the files |
| `nt/hal/` | HAL of maciNTosh and [Wack0/entii-for-workcubes](https://github.com/Wack0/entii-for-workcubes), changed. New: `bus.c`, `card.c`, `pmu.c`, `probe.s` | GPLv2, `nt/COPYING` |
| other directories in `nt/`, `mac/`, `tools/` | our own code | GPLv2 |
| `emulator/` | changes to MAME | BSD 3-Clause, like the MAME files they change |

Not included, and not covered by any of these licenses: Windows NT, its headers, libraries and boot sectors. A few files with a
Microsoft copyright that the build needs are listed in `.gitignore`; `tools/fetch-sources.sh` takes them from the projects above.
Nothing here grants any right to use, copy or distribute Windows NT or Mac OS.
