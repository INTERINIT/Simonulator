# 原始研究文字：README.md

来源路径：`3rdSoftware/Windows30-Experiment/README.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# IBM Simon Windows 3.0 real-mode experiment

## Why Windows 3.0

IBM Simon uses a 16 MHz NEC V30HL, an 8086-compatible processor without the
80286 protected mode required by Windows 3.1. Windows 3.1 removed Windows 3.0's
real mode, so a faithful Simon cannot execute it regardless of PC Card size.

Windows 3.0 is the last release that can run in real mode on an 8086/V30. The
Simon memory map supplies 640 KiB of conventional address space, and its LCD is
backed by a PC-compatible 640x200 monochrome CGA layout. This experiment
therefore uses `WIN.COM /R` and does not replace Simon's CPU with a fake 286.

## Current status

- added an isolated `melcard_16m` SRAM model, the maximum capacity addressable
  through the VG230's 24-bit linear PC Card aperture;
- built a 16 MiB CardTrick CIS + FAT12 image using 8 KiB clusters;
- verified both FAT copies and every allocated chain with an independent FAT12
  reader;
- booted Simon with the card and reached the native launcher through
  `Mobile Office -> Card Apps`;
- verified that `Start Windows` leaves Navigator and executes
  `D:\WINDOWS\WIN.COM /R`;
- implemented a two-stage DOS bridge which safely releases Navigator's
  conventional-memory allocations before Windows starts;
- verified Windows 3.0 real mode, USER/GDI, the CGA driver, keyboard module,
  Notepad and the native Clock application in the Simon emulator;
- selected Clock as the stable default shell because Program Manager exceeds
  the remaining real-mode memory budget on Simon.

The locally generated card can include files expanded from user-supplied,
licensed Windows media. Those Microsoft binaries must not be redistributed as
part of the open-source Simon emulator project.

## Supplying Windows files

For the seven 720 KiB Windows 3.0 setup disks, first create the Simon-oriented
real-mode tree:

```powershell
.\install_from_media.ps1 -MediaRoot 'D:\path\to\extracted-disks' `
  -OutputDirectory 'D:\path\to\installed\WINDOWS'
```

Build the card with that directory:

```powershell
cd D:\MAMESIMON\3rdSoftware\Windows30-Experiment
.\build_card.ps1 -WindowsDirectory 'D:\path\to\installed\WINDOWS'
```

The builder accepts DOS 8.3 names, recursively creates `D:\WINDOWS`, checks for
name collisions after upper-casing, and refuses files that do not fit. It does
not modify the supplied Windows directory.

Start the experiment with:

```text
D:\MAMESIMON\Start_Windows30_Card.bat
```

Then open `Mobile Office -> Card Apps -> Start Windows`.

## Remaining limitations

1. Program Manager does not fit reliably after the Windows real-mode core and
   Simon compatibility drivers are loaded; Clock is used as the default shell.
2. Add a Windows mouse driver that translates Simon digitizer events.
3. Route the emulator keyboard bridge into the Windows keyboard driver rather
   than only the ROM-DOS BIOS buffer.
4. Audit suspend and card-write behaviour under Windows.
5. Test on a physical machine only after the emulator path is stable. A 16 MiB
   SRAM card is experimental and is not claimed to be an official Simon size.

## Files

- `simon-windows30-experiment-16m.bin` - current writable card image
- `win30_launcher.asm` - native Navigator launcher
- `winstart.asm` - `WIN.COM /R` bridge
- `win_stage2.asm` - low-memory relocation and Navigator cleanup bridge
- `dos_launcher.asm` - ROM-DOS prompt bridge
- `install_from_media.ps1` - deterministic setup-media expander/configurator
- `make_win30_card.py` - CardTrick/FAT12 image builder
- `build_card.ps1` - reproducible build command
