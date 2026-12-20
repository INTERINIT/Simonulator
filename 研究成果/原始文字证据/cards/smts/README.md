# 原始研究文字：README.md

来源路径：`cards/smts/README.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# SMTS — Simon Tools 1.0

SMTS is an independent, native IBM Simon Navigator application for a 1.8 MB
SRAM PC Card. It does not patch an original Simon executable or draw a replica
UI. Navigator itself supplies the title/time bar, content panel, push buttons,
event handling, message pages, and standard Dock.

The main page title is `Simon Tools` and contains three native buttons:

- `Exit NAV` uses Navigator's application-switch service to launch a tiny DOS
  bridge. The bridge selects the Simon BIOS text console, detaches Navigator's
  display redirect, and starts the real `A:\COMMAND.COM /P`;
- `About` displays:

  ```text
  Simon Tools Ver1.0
  2026 By INTERINIT
  ONEW PRESENT
  ```

- `Dump` opens a native page with `Dump BIOS`, `Dump FlashROM`, and `Copy Disk`.

The standard Dock `?` action opens a native help page containing `Coming Soon`.
The other Navigator Dock buttons now use the same native application-switch
service: the phone shortcut opens `C:\PHONE.EXE`, Mobile Office opens
`C:\PHONE.EXE 1`, and Back returns to Mobile Office (the launcher that opened
Card Apps). Inside Dump, Back returns to the main page; inside Copy Disk, Back
returns to Dump. Simply terminating the SMTS process does not discard Navigator's
current page, so Back must request an explicit application switch.

## Dump operations

Open `Mobile Office -> Card Apps -> Dump`. All output goes to the inserted
PC Card, drive `D:`, and the program creates `D:\DUMP` if necessary.

| Button | Output | Contents |
| --- | --- | --- |
| Dump BIOS | `D:\DUMP\BIOS000.BIN` | All 131,072 bytes of the physical BIOS ROM |
| Dump FlashROM | `D:\DUMP\FLASH000.BIN` | All 1,048,576 bytes of physical Flash, including its 512-byte header |
| Copy Disk | `D:\DUMP\A`, `B`, or `C` | Files and subdirectories of the selected DOS drive |

ROM filenames advance from `000` through `999`; existing `.BIN` and `.TMP`
names are skipped. A new ROM dump is written as `.TMP` and renamed to `.BIN`
only after all bytes have been written and the file closed successfully. No
source ROM, source disk, or existing dump is overwritten.

`Copy Disk` opens a drive chooser (`Copy Drive A:`, `B:`, `C:`). It copies
hidden, system, and read-only files as well as ordinary files and empty
directories. File attributes and DOS modification timestamps are preserved.
Directory timestamps are not preserved (ROM-DOS 3's handle-based timestamp API
does not support that). Copying `D:` to itself is deliberately unavailable.
An already-existing target such as `D:\DUMP\C` is refused, not merged or
overwritten. Copying supports paths shorter than 128 bytes and up to 16 nested
directory traversal levels; deeper/longer trees fail safely.

Both operations check available card space before creating output. The default
card remains the official 1.8 MB size: BIOS and Flash fit together, but adding
an entire A: or C: copy normally requires another card or moving earlier dumps
off the card first. No larger card is required for these individual operations.
If a card error or removal interrupts a write, a new incomplete `.TMP` or disk
copy directory may remain. Do not remove the card during an operation; wait
for Navigator's result message, then close it with its native Back arrow.

The ROM routines read through the VG230 ROM0/ROM1 mappings on the guest CPU;
they do not contain a ROM image or ask the emulator/host to supply a dump file.
Copy Disk uses the real ROM-DOS file APIs, so C: contains the decompressed
system files while A: contains the original compressed-volume backing files.
Actual physical-Simon testing is still required before claiming hardware
compatibility; the tests below were performed in Simonulator.

## Build requirements

- Windows PowerShell 5.1 or PowerShell 7;
- NASM (`D:\MAMESIMON\msys64\usr\bin\nasm.exe`);
- Python 3 (`D:\MAMESIMON\msys64\ucrt64\bin\python.exe`);
- no external Python packages; the Simon-compatible CardTrick CIS and FAT12
  image builder are included in `make_smts_card.py`.

Build from PowerShell:

```powershell
cd D:\MAMESIMON\cards\smts
.\build_card.ps1 -Force
```

The result is `simon-smts-card-clean-1800k.bin` (1,835,008 bytes). Keep this
clean image as the master and make a writable copy for MAME or a physical
compatible SRAM card.

## Run

Use `D:\MAMESIMON\Start_SMTS_Card.bat`, then open:

`Mobile Office -> Card Apps`

The start script creates a new writable `simon-smts-card-working-dump-1800k.bin`
from the clean master on first use. Earlier `working-1800k` and
`working-dockfix-1800k` cards are left untouched in case they contain your files.
Subsequent starts retain the new card and its dumps. The pre-Dump clean master
was also retained as `simon-smts-card-clean-before-dump-20261003.bin`.

On unmodified Simon firmware the outer icon is necessarily named `Card Apps`:
the built-in Phone application owns that label and launches the fixed card
entry `D:\CARDTOOL.EXE`. SMTS is that independent card application, and its
native page title is `Simon Tools`. See `NAVIGATOR_API.md` for the reverse-
engineered evidence and API sequence.

After `Exit NAV`, the ROM-DOS prompt is genuine and therefore appears sideways
on Simon's physically rotated 640x200 LCD. Navigator and its pen UI are no
longer running; DOS input requires an emulated/attached keyboard. Simonulator's
CGA text renderer is required for this prompt—older builds show stripes or a
stale Navigator frame because they interpreted text memory as an APA bitmap.

## Source files

- `smts_native.asm` — native Navigator application and object table; built as
  `CARDTOOL.EXE`, `SMTSDUMP.EXE`, and `SMTSCOPY.EXE` using `SMTS_PAGE`;
- `smts_romdump.inc` — physical ROM mapping, bounded reads, safe file creation;
- `smts_copydisk.inc` — recursive ROM-DOS copying, capacity checks and cleanup;
- `smts_dos.asm` — minimal `.EXE` bridge from Navigator service `22h` to DOS;
- `make_smts_card.py` — MZ/resource/FAT12 card packager;
- `build_card.ps1` — reproducible one-command build.

## Verified dump results (2026-10-03)

Native SMTS buttons were operated through emulated pen input on an isolated
1.8 MB card. MAME exited normally before its persisted FAT12 image was read.
No ROM bytes were injected into guest memory or copied by the host into the
card. Both full-file comparisons passed, not just checks of their headers:

| Output | Reference | Size | SHA-256 (both files) |
| --- | --- | ---: | --- |
| BIOS000.BIN | `simonbios.bin` | 131072 | `c6dea6639822ba3806e0fc64620c10f974a843eff0714a51fbe204eba35c59f4` |
| FLASH000.BIN | `SIMONFlash.bin` | 1048576 | `f1854a07da0fbabae801fccee7e30e537d702ac907a2575d0d816036b2bf19ad` |

Copy C: was additionally checked by an independent DOS program that opened
both each original C: file and its D:\DUMP\C copy and compared every byte,
attribute, and modification timestamp: 49 files, 1,069,529 bytes, two directories
including the root, all matched. Both FAT copies and all allocated file chains
were checked. Historical host-extracted EXEs were not used as golden copies
because some had previously suffered CR/LF conversion.

Copy A: matched all nine files (1,026,477 bytes) in the original Flash's
embedded FAT12 volume. Copy B: passed the independent DOS comparison for
`PHONE.STA` (2,118 bytes) and its empty `FAX` directory on the fresh test boot.
Thus all three drive choices were exercised through the actual Navigator UI.

The safety regression produced an identical `BIOS001.BIN` while preserving
every existing file, then refused a second Flash dump with the capacity error
and no partial output. Screenshots also verified the Copy/Dump/main Back chain,
Coming Soon help, unchanged About text, Phone and Mobile Office shortcuts, and
the real DOS prompt after Exit NAV (BIOS text mode 03h).

Reproducible test tools are under `work/analysis/`: `run_smts_dump_test.py`,
`smts_dump_probe.lua`, `test_smts_copydisk.py`, `smts_copydisk_verify.asm`,
and `run_smts_safety_test.py`. They use separate test cards, not the user's
writable SMTS card. Detailed initial results are in
`smts-dump-both-20261003-115734/result.json` and
`smts-copy-verify-20261003-120037/result.json` beneath that directory.
Additional records: `smts-dump-copy-a-20261003-120250/result.json`,
`smts-copy-verify-20261003-120533/result.json`, and
`smts-safety-20261003-120323/result.json`.
