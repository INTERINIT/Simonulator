# 原始研究文字：NAVIGATOR_API.md

来源路径：`cards/smts/NAVIGATOR_API.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# Reverse-engineered IBM Simon Navigator API used by SMTS

SMTS does not patch `NAV.EXE`, `PHONE.EXE`, `SELECT.EXE`, their message files,
or the Simon ROM. It is an independent ROM-DOS executable launched from the
PC Card and registers its own UI with the resident Navigator service interrupt.

## Native entry and initialization

Navigator applications use a 36-byte request block. The application passes its
segment in `BX`, the request-block offset in `CX`, selects a service in `AX`,
and calls `INT 99h`.

The initialization sequence reconstructed from `SELECT.EXE` is:

1. service `01h` — install the application's request block;
2. service `21h` — obtain the current Navigator context;
3. service `29h` — install the message head and object table;
4. service `12h` — register each interactive object;
5. service `02h` — make the page current;
6. service `0Ch` — block in Navigator's event dispatcher.

The calls are wrapped as far functions (`PUSH CS`, near `CALL`, `RETF`), exactly
as in Simon's production Borland executables. `smts_native.asm` also declares
`CPU 8086`: the Simon V30/V20 decoder does not accept the 386-only `0F 8x`
near conditional branches that NASM may otherwise emit automatically.

## Native screen objects

Each object record is 34 bytes (17 words). SMTS registers the four standard
Dock objects, the title/time object, the content panel, and three normal
Navigator push buttons. Navigator paints them, performs hit testing, and
returns their IDs from service `0Ch`: `0064h..0066h` on the main page,
`0070h..0072h` on Dump, and `0080h..0082h` on Copy Disk. No framebuffer,
font, clock, button, title bar, or Dock renderer exists in SMTS.

The standard Dock actions also return IDs through service `0Ch`: `000Ah`
for Help, `000Bh` for Phone, `000Ch` for Mobile Office, and `000Dh` for Back.
The three navigation actions use the same `22h` application-switch interface
as `Exit NAV`; `PHONE.EXE` without an argument opens Phone, while argument
`1` opens Mobile Office. Back switches to Mobile Office because Card Apps is
entered from that launcher. Dump/Copy Disk use the same service to return to
their parent page. `INT 21h/4Ch` alone leaves the active Navigator
screen image in place and is not a valid Back implementation.

The object table is preceded by Navigator's 40-byte page-state image. Its
terminator record contains a far pointer back to that state. Omitting this
relationship lets service `02h` consume invalid page state.

## Native messages and Dock Help

Navigator message resources contain:

- a 32-bit header size;
- one 32-bit data-relative offset per record;
- a final 32-bit end sentinel;
- the record data.

SMTS keeps main labels, About, and Help in separate resources. About and the
standard Dock `?` action use service `2Ah` followed by service `20h`, matching
the built-in applications. Help is therefore a real Dock action, not an extra
button drawn by the application.

## Dump page and storage isolation

The three SMTS pages are compiled from the same native client with a different
`SMTS_PAGE` value. Service `22h` switches between `CARDTOOL.EXE`, `SMTSDUMP.EXE`,
and `SMTSCOPY.EXE`. This reuses Navigator's real process/page lifecycle rather
than replacing the live object table while its dispatcher owns it. New routines
and persistent data are placed before the table: Navigator uses bytes after
the object-table terminator as scratch storage.

ROM reads use the readable VG230 mapper selector at port `6Ch` and page
registers `6Eh/6Fh`. A0000h-A3FFFh is temporarily mapped to ROM0 (`A0h`) or
ROM1 (`B0h`). One 8 KiB half-page is copied with interrupts disabled; the
original mapping and selector are restored before interrupts or any DOS file
operation. BIOS consumes eight 16 KiB pages, Flash sixty-four. The LCD at
B8000h, CardWare apertures at B0000h/B4000h, and Navigator's EF000h data are
not borrowed. Client/stack range checks refuse unsafe placement.

Simon POST leaves the F0000h mapper entry disabled while the hardware's fixed
ROM0 reset alias remains readable. Therefore a disabled F0 entry is not proof
that all mapping is disabled. The dump routine tests the aperture against this
fixed ROM0 page-zero alias (or an explicitly mapped BIOS/RAM shadow), restores
the aperture, and refuses an all-FF/unmatched result. This distinction fixed
the first real-guest FE01 failure without changing MAME or the BIOS.

Storage routines use ROM-DOS INT 21h, independent DTA state for recursive
directory enumeration, and create-new (`5Bh`) semantics. During an operation,
an INT 24h handler returns Fail instead of leaving an invisible DOS
Abort/Retry/Ignore prompt under Navigator; the previous vector is always
restored on return. Capacity, duplicate-output and general errors use the same
native `2Ah/20h` message-page services as About and Help.

`SMTSSTAT0/1/2` and `SMTSROMD` are passive diagnostic tags, followed by status
words. Automated tests may read them but never alter them to force success.

## Native application switching and Exit NAV

Service `22h` is Navigator's application switcher. Reverse tracing its handler
at physical `43558h` showed that it canonicalizes the supplied command, forces
and validates an `.EXE` filename, opens it, and inserts it into Navigator's
process table. It is not a general `EXEC` function and consequently rejects
`COMMAND.COM /P`.

SMTS therefore asks service `22h` to launch `D:\\SMTSDOS.EXE`. That bridge is
an independent ROM-DOS executable which selects BIOS mode 3, clears the
Navigator display-redirection flag at `EF00:0FD7`, and then executes
`A:\\COMMAND.COM /P`. Reverse tracing showed that `COMMAND.COM` reaches the
BIOS through `INT 21h`, `INT 29h`, and `INT 10h/AH=0Eh`; while the redirect
flag remains set the BIOS intentionally discards those characters. This
preserves the real Navigator process-switch and ROM-DOS console paths instead
of terminating or modifying an original Simon application.

## PC Card application entry constraint

The stock Simon exposes one software-card entry in Mobile Office. Its visible
name, `Card Apps`, comes from `PHONEMSG.@US`, and the action always switches to
`D:\\CARDTOOL.EXE`. There is no card-side name or icon metadata lookup before
that switch. Renaming the outer Mobile Office icon to `SMTS` would therefore
require patching the built-in Phone resource/application, which this project
intentionally does not do. The unmodified route is:

`Mobile Office -> Card Apps -> D:\\CARDTOOL.EXE (Simon Tools)`
