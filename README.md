# Windows NT 4.0 on the PowerBook 1400

ARC firmware, HAL and drivers that make Windows NT 4.0 for PowerPC run on an Apple PowerBook 1400, a machine it never
supported. The PowerBook 1400 (PowerPC 603e, 1996) has no ARC firmware, no Open Firmware, no PCI bus and none of the I/O chips
NT expects.

On 24 December 2026 it booted to the desktop on a real PowerBook 1400cs/133 with 48 MB RAM, from the internal disk, with network
and sound.

<img src="photos/system-properties.jpg" width="360" alt="PowerBook 1400cs/133 running Windows NT 4.0; System Properties shows PowerPC 603e, PowerBook 1400 (product ID blurred)">

**There is no Windows NT in this repository.** It contains only source code and instructions. You need your own Windows NT
Workstation 4.0 CD with the `PPC` directory. Please don't ask for Microsoft files or finished disk images.

**Status: experimental, and not stable yet on the real machine.** See the known problems below. This writes to boot files and
disks. Have a backup.

## What works

| Part | Emulator (MAME) | Real machine |
|---|---|---|
| Boot to the desktop, 800×600, 32768 colours | works | works |
| Keyboard, trackpad | works | works |
| Internal IDE disk | works | works |
| Installation from CD | works | not tried; we copied an installed system |
| Network: 3Com 3C574-TX (NE2000 in the emulator only) | works | works: file sharing |
| Sound playback, 8 to 48 kHz | works | works, with gaps while much network data arrives |
| Sound recording | works | not verified |
| Boot from a CompactFlash card, started from Mac OS | works | not tried |
| PC Card hot-plugging | works | inserting a CF card once caused a blue screen |
| Battery icon, brightness, screen and disk power saving | works | not checked in detail |
| Deep sleep, SCSI, floppy | not supported | not supported |

## Known problems on the real machine

- **Blue screens happen.** The latest one, on 25 December 2026 (STOP 0x1E), came about an hour after the current disk driver was
  installed, which had passed its read, write and copy tests. The cause is not known. The HAL now adds a diagnosis to the blue screen:
  registers, the memory read just before the fault, and the last disk requests. A photo of it is the most useful bug report.
- Once, a 4 KB page of a loaded DLL contained wrong data. We could not reproduce it, and the cause is not known.
- Programs can stop for up to 3.4 seconds while a lot of network data arrives. Sound with small buffers has gaps then.

## How it works

1. **ARC firmware** ([`arcfw/`](arcfw/)), based on Wack0's [maciNTosh](https://github.com/Wack0/maciNTosh). NT for PowerPC is started by
   ARC firmware; this one runs from the boot menu or from a small Mac OS program and starts NT's own loader.
2. **A HAL** ([`nt/hal/`](nt/hal/)), also based on Wack0's work, with new code for the interrupt chips, the PMU and the PC Card
   controller of this machine.
3. **Drivers** ([`nt/`](nt/)) for disk, input, graphics, network and sound. They carry the names of stock drivers, so that Setup
   installs them without further changes.

| Part | Source | File in NT |
|---|---|---|
| HAL | `nt/hal/` | `hal.dll` |
| IDE disk, CD-ROM | `nt/pbide/` | `atapi.sys` |
| Keyboard, trackpad | `nt/pbinput/` | `i8042prt.sys` |
| Graphics | `nt/pbvideo/`, `nt/pbdisp/` | `psidisp.sys`, `psidisp.dll` |
| Network | `nt/pbnet/` | `ne2000.sys` |
| Sound, recording, beep | `nt/pbsnd/` | `beep.sys` |
| Battery, brightness, card eject | `nt/pbpower/` | `PowerBook power.exe` (Startup group) |

The NT kernel and the applications are the original ones. More in [docs/PORTING.md](docs/PORTING.md).

## Building

You need x86-64 Linux with Podman, Wine, Python 3, xorriso, cabextract, mtools, dosfstools and hfsutils. The build uses compilers in
containers and, under Wine, the assembler and linker that come with entii-for-workcubes.

```sh
tools/fetch-sources.sh              # third-party sources at the tested revisions -> ext/
tools/build-compiler.sh             # PowerPC NT compiler (peppc)
tools/make-import-libs.sh nt4.iso   # import libraries from YOUR CD -> lib/
arcfw/build.sh                      # arcfw/build/pb1400arc.elf
nt/build.sh hal pbide pbinput pbvideo pbdisp pbnet pbsnd pbpower    # -> nt/out/
mac/build.sh                        # start program for Mac OS (after arcfw/build.sh)
tools/make-cd.sh nt4.iso nt4-pb1400.iso
```

The new CD image contains Microsoft's files. It is for your own use and may not be passed on.

## Installing

We installed NT on a disk image in MAME and moved the result to the PowerBook. There is no installer for the real machine.

1. Build MAME with the PowerBook 1400 driver from [netbsd-pb1400](https://github.com/huppiflupp/netbsd-pb1400) (`emulator/`), then
   apply `emulator/mame-pb1400.patch` on top. The patch also corrects a bug in MAME's PowerPC recompiler; without it all fonts in NT
   are 255 times too tall.
2. Create an empty disk with `python3 tools/disk.py disk.img 2000`, start `arcfw/build/pb1400arc.elf` in MAME with the disk and the CD,
   and run Setup. `tools/update-image.sh disk.img` replaces the HAL and the drivers later.
3. Move it to the PowerBook:
   - **CF card, started from Mac OS:** `tools/make-card.sh disk.img card.img` makes a card image with a small Mac volume. Open "Start
     Windows NT" on it. The program quits everything, unmounts the volumes and jumps into the firmware; it writes to no disk.
     So far tested in the emulator only.
   - **Internal disk, started from the boot menu:** the variant of the boot menu in
     [rhapsody-pb1400](https://github.com/huppiflupp/rhapsody-pb1400) starts the firmware with key 6. This is how the real machine runs
     it, but the disk was laid out by hand; read "Shared disk" in [docs/PORTING.md](docs/PORTING.md) first.
     A [graphical boot menu](https://github.com/huppiflupp/bootmenu-pb1400) can replace it.

Use Windows NT 4.0 only in a network you trust. It has received no security updates for more than 20 years.

## Repository layout

| Path | Contents |
|---|---|
| `arcfw/` | ARC firmware |
| `nt/` | HAL, drivers and test programs (`disktest`, `soundtest`, `rectest`, `irqstat`; the first two and `irqstat` log to `C:\PBTEST`) |
| `mac/` | start program for Mac OS |
| `tools/` | build scripts, disk, card and CD images |
| `emulator/` | changes to MAME |
| `docs/PORTING.md` | technical notes |

## The PowerBook 1400 projects

| Repository | What it is |
|---|---|
| [bootmenu-pb1400](https://github.com/huppiflupp/bootmenu-pb1400) | graphical boot menu that starts all of them |
| [netbsd-pb1400](https://github.com/huppiflupp/netbsd-pb1400) | NetBSD, and the MAME driver for the PowerBook 1400 |
| [beos-pb1400](https://github.com/huppiflupp/beos-pb1400) | BeOS R5 |
| [rhapsody-pb1400](https://github.com/huppiflupp/rhapsody-pb1400) | Apple Rhapsody DR2 |
| **winnt-pb1400** (this one) | Windows NT 4.0 |
| [aros-pb1400](https://github.com/huppiflupp/aros-pb1400) | AROS |
| [os2-pb1400](https://github.com/huppiflupp/os2-pb1400) | OS/2 Warp (PowerPC Edition) |
| [adb-pico](https://github.com/huppiflupp/adb-pico) | Raspberry Pi Pico as an ADB keyboard, for remote control |

## Credits

Firmware, HAL and toolchain stand on the work of [Wack0](https://github.com/Wack0): maciNTosh, entii-for-workcubes and peppc. Without
them this would not exist. The PowerBook 1400 code was written by Claude (Anthropic's AI), working with the owner of the PowerBook, who
tested it on the real hardware. Hardware knowledge comes from the NetBSD and BeOS ports to the same machine, MAME and measurements on
the real machine.

## Legal

GPLv2, with some parts under other licenses; see [LICENSES.md](LICENSES.md). Windows NT is proprietary software of Microsoft and not
covered by them. Windows NT, Mac OS, PowerBook and other names are trademarks of their owners. This project is not affiliated with or
endorsed by any of them.
