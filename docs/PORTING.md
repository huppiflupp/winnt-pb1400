# Porting notes

## Differences of the real machine

| Topic | Finding | Consequence |
|---|---|---|
| PC Card controller (TREX) | shares one edge-triggered interrupt line with the IDE chip (Baboon) | `nt/hal/card.c` acknowledges both sockets on every interrupt |
| Interrupt masking | masking in the Whitney ICR was suspected of losing interrupts | `nt/hal/ints.c` masks at the VIAs, like NetBSD |
| Lost disk interrupts | possible | a timer in `nt/pbide` looks for them four times a second |
| Expansion bay without a drive | does not answer, and an access can hang | probe before use |
| PMU | edges get lost | polled every 0.5 s in addition |
| Data cache | on when the boot menu hands over | flushed before switching |
| Brightness | 1 is bright, 96 is dark, 0 and values from 100 are off | converted |
| Sound chip | always plays 22050 Hz | the driver converts all rates |

On its first starts on the real machine NT stopped twice during startup. The masking and the timer above were added after that, and it
has started since. That they were the cause is not proven; the emulator never showed the problem.

## Display

NT's PowerPC frame buffer driver was replaced by a miniport (`pbvideo`) and a display driver (`pbdisp`) for the ECSC chip. As long as
the HAL owns the screen, it shows a status line at the bottom right, all values hexadecimal: `T` seconds, `D` disk requests done, `I`
external interrupts, `E` early ones, `W` found by the watchdog, `R` rescued by the disk driver, `S` seconds of the current request.

## Shared disk

NT can live on one disk with Mac OS and other systems. This was done by hand; there is no tool for it here.

- Sector 0 carries both the Apple driver map and a PC partition table, but it must **not** end in `55 AA`: with that signature the Mac
  ROM crashes before the boot menu. The firmware (`arcfw/source/arcdisk.c`) and `nt/pbide` recognise the disk by its NT disk signature
  `0x14001400` and add the two bytes when the sector is read.
- **Do not use fdisk or similar tools on such a disk.** They write `55 AA`.
- The partition with the ARC variables and the ARC system partition are below 1 GB on our disk, because firmware and HAL use
  32-bit byte addresses for them. The NT partition itself can be further back.
- On such a disk `nt/pbide` only lets NT write to its own three areas. Checked in the emulator: under write load no sector outside them
  changed.

## Sound

Measured with a microphone in front of the real machine: 1 kHz tones at all sample rates from 8 to 48 kHz, 8 and 16 bit, mono and
stereo, came out at 1000.0 Hz and 98 to 99 % pure, also with 100 quick starts in a row, pause and stop.

Under network and disk load a buffer of 8.5 seconds plays without a gap. With four buffers of 40 ms there were gaps of up to 3.4
seconds, because the program gets no processor time. A high thread priority reduces this to two gaps of 10 ms.

## Emulator

MAME's PowerPC recompiler did not set condition field CR1 for instructions such as `fctiw.` and `mffs.`. NT uses it when it converts
floating point numbers. `emulator/mame-pb1400.patch` corrects that and adds a 3C574, card changes, battery, brightness and microphone.
Environment variables:

| Variable | Effect |
|---|---|
| `PB_REAL=1` | stricter model, after measurements on the real machine |
| `PB_TREX_CARDS=FILE` | two digits for socket 0 and 1: 1 card inserted, 0 removed; read continuously |
| `PB_BATTERY=FILE` | "flags charge maximum current voltage" |
| `PB_MIC=FILE` | microphone signal: 16 bit stereo, 22050 Hz, no header |
| `PB_SND_LOG=1`, `PB_PMU_LOG=1`, `PB_TREX_LOG=1` | log accesses |

After "Restart" in NT the emulator shows the Mac firmware, because MAME loads the kernel only once. Start it again.
