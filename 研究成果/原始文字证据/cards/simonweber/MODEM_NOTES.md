# 原始研究文字：MODEM_NOTES.md

来源路径：`cards/simonweber/MODEM_NOTES.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# SimonWeber modem and RF findings

These notes separate original-hardware evidence from emulator behavior. No
original ROM code is distributed here. Addresses below identify observations
in the project's local ROM/runtime captures, not addresses to patch in a guest.

## Two serial devices, not two interchangeable modems

- COM1, `03F8h`, IRQ4 is the Mitsubishi cellular RF deck's three-wire control
  interface. Telephone power, registration, originate, answer, release and
  voice-channel status go here.
- COM2, `02F8h..02FFh`, IRQ3 is the onboard Cirrus CL-MD1224/CL-MD1624 data/fax
  modem. Its UART takes Hayes commands and then serial data.
- The RJ11 accessory connects an analog telephone line to that **same COM2
  modem**. It is not a second external COM3 modem. The 33-pin accessory
  connector exposes analog signals (`TRANS`, `MIC`, `AVREF`, `OHREL#`) and
  identification pins. COM1 can also be multiplexed to the external serial
  connector; changing that multiplexor would steal the RF control link.

Primary evidence: IBM *Simon Service Manual*, PDF pages 29, 31 and 32 in
`work/simoneer-history/Technical_documents`. Page 29 specifies the Cirrus chips,
COM2, IRQ3 and 2400-baud diagnostic sequence (`ATZ`, `ATE0`, `ATV0`, `ATI4`).
The loopback test uses `AT\N1` and `AT&T8` at 1200/2400 baud and requires the
RJ11 adapter/loopback plug. Page 32 describes `ATH1`/`ATH0` driving `OHREL#`,
ID0/ID1 on VG230 GPIO0/GPIO1, and ID2 read from port `0171h` bit 3.

The manual calls the sleep-enable signal **MODEMON**. Its exact board mapping
has not been conclusively established. No guessed GPIO write was added.
Original Mail's routing/reset sequence is used; physical-hardware modem wake
and external line negotiation still need a real Simon/RJ11 validation.

### Live accessory identification in MAME

Tab > Machine Configuration > **RJ11 Modem Adapter** now offers Disconnected
(default) and Connected. Lua uses port `:MODEM_ADAPTER`, field
`RJ11 Modem Adapter`, `user_value=0/1`. It alters physical input samples only:
connected pulls GPIO0/GPIO1 and port 0171h bit 3 low, yielding connector ID 0.
The BIOS helper `F000:C0CB` re-samples these pins on **every A000 and A008**;
software sees changes on its next query without reboot or a guest RAM patch.
No speculative accessory-change interrupt is injected.

Original Mail's exact branch is at captured `5B01C..5B021`: zero goes to its
landline branch. Runtime DS=6544h; `6544:31CF` is “Cellular call...” and
`6544:31E0` is “Placing landline call”, proving the branch's user-visible
meaning. The current disconnected emulator retains its previous ID 4:
BIOS initializes VG230 register 33h to 08h (`F000:BD47`), and the existing
0171h input returns ID2 high. **This does not prove a physical unplugged
Simon has ID 4.** The full physical accessory ID table remains unverified;
keeping the established disconnected model avoids inventing one.

## Original RF BIOS API

The entry point is **INT 15h, AH=A0h**, not INT 6Bh. An earlier emulator comment
confused RF Conversation status `6Bh` with an interrupt vector. Mail's optional
INT 6Bh references are a different serial backend, and its captured vector was
null. The browser never calls INT 6Bh.

| AX | Parameters/result | Original behavior |
|---|---|---|
| A000h | ES:BX returned | Pointer to live RF status; do not hard-code its address |
| A001h | ES:BX ASCIIZ number, DX=0 data / DX=1 voice | Queue native originate frame |
| A002h | DX as above | Native answer |
| A003h | none | Hang up (deck byte 88h) |
| A004h | CF reports failure | Power/reset/POST; **not** the complete Phone Power sequence |
| A005h | none | Power down |
| A008h | BX=0..3 | Audio/connector routing |
| A00Ch | none | COM2 reset: board-latch bit 1 pulse, settle, MCR=0Bh |
| A010h | ES:BX ASCIIZ bytes | Raw native RF command queue |
| A011h | AL byte, CF empty | Read RF receive queue |

Evidence: ROM `F000:B613..B9B3`, transmit helpers `BA64..BAA5`, and connector
identification helper `C0CB..C0FF`. The observed status block was `EF00:0090`,
but `weber_rf.inc` obtains it from A000 on every poll.

| Status offset | Meaning |
|---|---|
| +00h | Signal value |
| +01h | Raw RF state: 64h idle, 66h page response, 6Ah alerting, 6Bh conversation |
| +02h, bit 0 | Off-hook / voice channel in use |
| +02h, bit 1 | Deck POST/readiness indication |
| +04h, bit 0 | **No service**, not the Phone Power switch |
| +04h, bit 1 | Registered / in service |
| +0Ah | BIOS audio-control latch shadow |
| +0Bh & 7 | Connector ID; original Mail selects landline when zero |

The RF receive interrupt at `F000:8217` stores raw 60h..6Fh states at +01h.
`F000:81CB` sets readiness on POST 21h. `F000:826F` and `827E` set no-service
and registered flags respectively. These flags are not interchangeable.

## Complete startup and data-call sequence

1. Reject an already-active incoming/ringing/conversation transaction.
2. If the deck is not ready, call A004 and wait for status +02h bit 1, with a
   bounded deadline. This only executes the hardware POST/reset.
3. Complete Phone Power with RF `7Fh` using A010. Original PHONE.EXE does this
   at captured address `5BBC1`, through `59F84` and the A010 call at `5A1E7`.
   Its A004/readiness wait is at `59FA4..5A01B`.
4. Wait for **both** registered (+04h bit 1) and idle state 64h.
5. Originate through A001 with DX=0. The ROM serializes
   `18h + number + 89h + 1Bh`. Wait for Conversation 6Bh.
6. Snapshot COM2/PIC/IRQ3 state. Original Mail then calls A008 with BX=1,
   A00C, and waits 2000 ms (`mail-runtime.bin`, physical `5AFFC..5B013`).
7. Configure COM2 for 2400, 8N1. Reset/configure with `ATZ`, `ATE0V1`.
8. Cellular mode uses **bare `ATD`**: the RF BIOS already dialed the number.
   RJ11 mode instead sends `ATDT<number>` directly to COM2.
9. Only after the modem's complete `CONNECT` response may HTTP bytes be sent.
10. Finish with guarded `+++`, consume its separate OK, then `ATH0`. Restore
    COM2/IRQ3/PIC, release an RF call owned by this application, and restore
    the prior representable native audio route. Do not turn off a phone that
    the user had already left in standby.

The initial test stopped at step 2: A004 generated POST traffic but no 7F,
so there was no registration and no outgoing call. Adding the original 7F
sequence fixed this; no BIOS status bytes were forced.

## UART ownership and route restoration

The resident INT14 serial TSR exposes AH=80h and signature AH=E1h. Its AH=81h
and AH=82h are not a lossless suspend/resume pair: disable changes the vector,
IER and PIC, while enable reinitializes baud/framing. The browser therefore
temporarily owns IRQ3 directly and leaves the TSR's logical state and ring
buffer alone. All original UART fields, including DLAB, and the original
vector are restored. Only IRQ3's PIC bit is restored; unrelated live mask
changes are preserved. COM1/IRQ4 remains installed throughout.

`web_ticks` reads BIOS `0040:006Ch` without consuming the midnight flag that
INT1A/AH00 clears. Guest tests observed the standard approximately 18.2 Hz rate.
Deadlines also work across the low-word tick wrap.

Original Mail proves BX=1 for modem routing, but did not establish a universal
"always restore BX=0" rule. `weber_modem_prepare` instead matches the saved
+0Ah shadow against the exact original BIOS A008 mappings. The ROM jump table
is at `F000:B5B2`, with targets `B7CD`, `B811`, `B83B`, `B865`. Only a mode
which exactly recreates the previous latch value is saved/restored. An
unrepresentable prior state is deliberately not assigned a guessed mode.

## Emulator corrections and verification

- Ordinary plus bytes, including embedded `+++`, must reach the data bearer.
  Only exactly three pluses surrounded by one-second Hayes guard intervals
  switch to command mode. The former implementation dropped plus bytes.
- Modem carrier and online-data mode are separate. `+++` must keep carrier
  asserted, and a following `ATH0` must still send release to the switch.
  COM2 MSR bit 7 now reports that data carrier, independently of COM1's RF
  call status. The current emulator implements the default one-second guard;
  configurable Hayes S12 timing is not implemented.
- `test_serial.py` runs the actual assembled 8086 save/open/close routines
  against an 8250/PIC/IVT model. Sixteen combinations cover DLAB, UART fields,
  vector restoration, unrelated PIC changes and BIOS tick reading.
- `work/analysis/simonweber-research/test_modem_escape.py` runs an isolated
  MAME COM2 test on port 5674. All 256 octets, single/double/four pluses,
  embedded/invalid escapes, proper escape, carrier retention and final release
  pass. Test output lives in its `modem-escape` subdirectory.
- A real guest/native-touch run in `work/analysis/simonweber-e2e-100011`
  reached browser stage 4 and displayed the fetched SimonWeber home page.
  The switch observed RF origination, connection, the GET request and a
  427-byte response. This is emulator integration evidence, not a physical
  Simon certification or a full AMPS RF/baseband modem implementation.
