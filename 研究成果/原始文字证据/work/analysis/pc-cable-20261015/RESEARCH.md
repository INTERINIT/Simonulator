# 原始研究文字：RESEARCH.txt

来源路径：`work/analysis/pc-cable-20261015/RESEARCH.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

IBM Simon Link PC cable: evidence audit (2026-10-15)

Scope: read-only examination of manuals, existing ROM/RAM captures, original
REMSERV/REMDISK machine code, and IBM's connector-identification patent.
No emulator source, ROM, configuration, or running Simon instance was changed.

RESULT

The original interface calls for a Link PC cable on the shared bottom 33-contact
option connector. It exposes COM1 after firmware switches the COM1 mux. This is
enough to model a PC-cable accessory and serial connection in MAME. It does NOT
establish a physical DIY cable pinout, voltage level on the 33-contact side, or
whether the retail cable contains an RS232 level translator. A charging cradle
is not a demonstrated requirement of the Link PC path.

1. DIRECT FACTS FROM ORIGINAL SOFTWARE

FILERMSG.@US in the original C: dump, around file offsets 0x5C36 and 0x5CC6,
explicitly prompts the user to plug in the Link PC cable and retry. Immediately
before this it asks for Phone Power to be switched off. Later text allows a
fresh battery or optional battery eliminator during Link PC. Thus the UI names
a cable, not a synchronization cradle; it does not describe the cable's guts.

Original file:
D:/MAMESIMON/work/analysis/smts-dump-copy-c-20261003-115401/extracted/DUMP/C/FILERMSG.@US

Independent disassembly of existing relocated SELECT RAM capture:
D:/MAMESIMON/work/analysis/native-control-catalog/capture-extra/filer-system-memory-1m.bin

  6CA24..6CA34: read RF status block +0Bh, mask with 7, require value 2
  6CA36..6CA49: read 0172h, OR 4, write 0172h (external COM1 mux)
  6CB37..6CB4B: read 0172h, AND FBh, write 0172h (return RF COM1 mux)

These are linear addresses in this one capture, not universal addresses.
The bit-2 direction is confirmed by combining this code with the service
manual's explicit RF-deck/external-connector description.

2. ACCESSORY IDENTIFICATION IS RESISTIVE, NOT A SERIAL HANDSHAKE

Primary published source: IBM US5619684A, filed 1994-07-25, Figures 2A-2H,
especially Figure 2C and its description:
https://patents.google.com/patent/US5619684

The patent describes the RS232 interface cable as option connector 126(2),
cable 202. It places pull-down resistors at ID0 and ID2, leaves ID1 without
that pull-down, yielding 010. The generic decoder drawing provides pull-ups;
absence of an accessory yields 111. The document does not provide resistance
values or manufacturing pin numbers. This independently corroborates the
firmware's value-2 check. Do not replace the documented resistors with an
assumed direct short in physical construction instructions.

The patent's displayed bit ordering is ID0, ID1, ID2; 010 happens to be symmetric.
Do not generalize another accessory's numeric ID from this ordering without
matching it to the actual BIOS packing. The patent is evidence for the design
and ID mechanism, not proof that every described accessory was sold unchanged.

3. VISUALLY VERIFIED SERVICE MANUAL PAGES

Original:
D:/MAMESIMON/work/references/history/Technical_documents/Simon Service Manual.pdf

PDF 31 / footer B2981-31, External Wrap Diagnostics:
The external connector combines keyboard, COM1, external telephone hookups,
accessory ID and power. Its signal list contains TXD, RXD, CTS#, RTS#, DSR#,
DTR#, DCD#, RI#, ID0/1/2, KBDCLK/KBDATA and grounds, among other signals.
The figure wires a diagnostic wrap plug with no external logic. Repeated
numbers 1 through 7 label diagnostic loopback nets/groups. They are NOT pin
numbers. The drawing gives no physical orientation or mating-face numbering.

Diagnostic wrap connections are:
  group 1: RTS# to CTS# and DCD#
  group 2: TXD to RXD
  group 3: DTR# to DSR# and RI#
  group 4: OHREL# to ID2
  group 5: KBDATA to ID0
  group 6: KBDCLK to ID1
  group 7: AVREF to TRANS via a resistor
These belong to the service wrap plug, NOT the Link PC cable. In particular,
do not copy those groups as a null-modem cable wiring diagram.

PDF 32 / footer B2981-32:
COM1 is switched from the RF deck to the external connector. MCR controls
RTS#/DTR#; MSR observes CTS#/DSR#/RI#/DCD#. IRQ4 is masked and its vector saved
before switching, with COM1 operating state restored before switching back.
ID0/ID1 connect to VG230 GPIO0/GPIO1; ID2 is observed at 0171h bit 3.
KBDCLK/KBDATA use open-collector drivers. The text does NOT extend that
electrical description to COM1 TXD/RXD or modem-control lines.

Rendered pages used for visual inspection:
  service-31.png
  service-32.png

4. ORIGINAL MACHINE CODE: WHAT HARDWARE HANDSHAKING IT ACTUALLY NEEDS

All EXE addresses below are load-image-relative; add 0x200 for file offsets.
Original Simon REMSERV.EXE v1.0K, 9857 bytes:
D:/MAMESIMON/work/analysis/smts-dump-copy-c-20261003-115401/extracted/DUMP/C/REMSERV.EXE

  162C UART initialization: COM1 base 03F8h (COM2 alternative 02F8h).
  1637..163D default LCR is 3 (8N1).
  16F4..1703 MCR = 0Bh: DTR + RTS + OUT2 asserted.
  10AC..10B9 message receive requires MSR bit 5 (DSR).
  1204..1211 message transmit requires MSR bit 5 (DSR).
  18B6..18DC byte transmit waits for LSR bit 5 (THRE), then writes THR.

Scanning the original REMSERV code found no CTS or DCD tests gating its byte
transmitter. The observed requirement is DSR present/ready, not per-byte
RTS/CTS flow control. The hardware still has CTS/DCD/RI inputs and should expose
their actual state; lack of a software test does not authorize inventing cable
wiring or permanently asserting every signal.

Preserved 1998 REMDISK.EXE v6.22 (not a confirmed Simon-branded retail disk):
D:/MAMESIMON/SimonSuite/original/romdos622/REMDISK.EXE

  0913..0922 MCR = 0Bh.
  14B8..14C7 parses /H and sets DS:0078 = 1.
  0C58..0C75 reads MSR & 20h only when that flag is set; otherwise returns 20h.
  0B11..0B37 byte transmitter waits THRE, not CTS.

Its /H help says Hardware Handshaking, but the audited implementation's check
is DSR. Simon's older REMSERV checks DSR unconditionally, even if the PC client
is launched without /H. A pure TX/RX byte tunnel with DSR low will therefore
fail. Prior synthetic protocol tests hardcoded MSR=20h and are not proof of
real modem-control wiring or an end-to-end MAME link.

5. ELECTRICAL AND PHYSICAL LIMITS

The patent calls the accessory an RS232 interface cable. This proves its PC
interface role, but it does not place a line-level converter on either side of
the 33-contact connector. Service signals with # suffix are logical active-low
names, not a voltage specification. Do not infer TTL, 3.3 V, 5 V, or bipolar
RS232 at that connector from these names or from a PC-compatible UART alone.

The ten-page Sweetspot Logics.pdf was visually surveyed. It is explicitly
PRELIMINARY prototype circuitry with Motorola phone connections, not a verified
production Simon connector schematic. It supplies no basis for substituting
production Link PC pin numbers or levels. Low-resolution survey renders are
saved as sweetspot-01.png through sweetspot-10.png for traceability.

Still missing for fabrication: production connector orientation and numbered
pinout, line driver/receiver placement, ID resistor values, the retail cable's
control-signal wiring, and a real electrical measurement or accessory schematic.

6. EXECUTABLE NEXT STEPS

A. Emulator: model one mutually exclusive external accessory (none/RJ11/PC
   cable/keyboard), with PC cable returning ID010 on actual ID inputs. Make
   0172h bit 2 select COM1 transmit, receive, and modem-control signals between
   RF and external endpoints. Do not fake the RF status RAM block.
B. Independent serial endpoint: expose DTR/RTS outputs and DSR/CTS/DCD/RI inputs.
   Model a documented virtual null-modem wiring as a test topology, explicitly
   not a claim about the original cable. Keep carrier/readiness dependent on
   peer connection rather than fixed MSR constants.
C. Isolated guest test: unmodified Filer + REMSERV + historical REMDISK; start
   at 4800 stream or 19200 packet (9600 incompatibility is already recorded in
   SimonSuite/docs/PROTOCOL.md). Use a disposable copied guest disk. Verify
   entry/exit mux switching, IRQ4 restoration, unplug/DSR loss, and read-only
   disk mapping before any write test. Do not use the user's running instance.
D. Physical reconstruction: obtain retail Link PC accessory instructions or a
   production board/cable schematic and connector face drawing; otherwise
   inspect an original cable's continuity/components and measure inactive
   signal levels before choosing a UART adapter. Existing facts alone cannot
   distinguish a passive cable from a cable containing level-conversion parts.

7. URGENT FOLLOW-UP: EXTERNAL KEYBOARD ID BIT ORDER CONFIRMED

Original 131072-byte D:/MAMESIMON/simonbios.bin, file offsets below:

  C0CB: push ds / push dx
  C0CD: mov ax, EF00h; mov ds, ax
  C0D2..C0E0: save indexed-register selector, read VG230 index 33h
  C0E1: and al, 3
  C0E3: mov [009Bh], al
  C0E6: mov dx, 0171h
  C0E9: in al, dx
  C0EA: shr al, 1
  C0EC: and al, 4
  C0EE: or al, [009Bh]
  C0F2: mov [009Bh], al
  C0F5..C0F9: restore indexed-register selector
  C0FA: mov al, [009Bh]
  C0FD..C0FF: pop dx / pop ds / ret

Therefore the BIOS number is (GPIO33 & 3) | ((port171 >> 1) & 4), i.e.
  bit0 = ID0, bit1 = ID1, bit2 = ID2.

EF00:009B is RF state block EF00:0090 + 0Bh. The A000 path calls this routine
at B61F and returns ES=EF00h/BX=0090h. The A008 path calls it at B7BC before
accessory routing. Boot code also calls at BFBB, compares AL with 6 at BFBE,
and sets EF00:00BD to 1 on that match.

The patent's external-keyboard cable has ID0 low, ID1 high, ID2 high. It prints
ID0:ID1:ID2 as 011, but the production BIOS packs that as numeric 6 (110b).
For MAME keyboard attachment, GPIO33 bits 1:0 must read 10b and port171 bit3
must read 1. Giving numeric 3 would represent ID0=1, ID1=1, ID2=0 instead.

PC cable's 010 is unaffected by reversing printed bit order. RJ11 is 000 and
no connector is 111. All attachments share one physical connector and must be
mutually exclusive in the emulator. This audit does not recommend enabling an
interactive PC-cable choice until its serial/mux/control-line path exists.

8. FINAL BOUNDED ACCESSORY-DOCUMENT SEARCH (2026-10-15)

Read-only follow-up, bounded to approximately ten minutes. No mass download,
no source/project edits, no live emulator interaction, no third-party contact.

The live simoneer/history Technical_documents directory was enumerated using
GitHub's public contents API, not just the older local checkout:
https://api.github.com/repos/simoneer/history/contents/Technical_documents
https://github.com/simoneer/history/tree/master/Technical_documents

Its 14 entries are the two Simon user manuals, Simon service manual, three
Mitsubishi DT22X documents, Sweetspot Logics, two VG230 specifications, Neon
Tidalwave specification, two usability papers, Patents.md, and the 1993 UI
design-documents directory. No separate Link PC cable or PC connectivity kit
instruction sheet, accessory parts catalog, or retail cable schematic was
listed. This is a directory-scope finding, not proof that no such document
exists elsewhere.

Five selected pages from already-local promotional PDFs were rendered and
visually inspected: BellSouth fact sheet pp.1-2 and long Simon brochure
pp.10-12. The brochure's optional-accessory page lists RJ11 connection cable
and other accessories, but gives no PC-cable wiring or part number. Its
Reorder #100 is literature ordering information, not a cable part number.
These dated marketing pages cannot establish that a later PC kit was never
sold. Renders are retained as bell-fact-1/2.png and long-brochure-10/11/12.png.

Searches for IBM/BellSouth Simon Link PC cable, serial cable, PC connectivity
kit, 33-pin pinout, DTR, and part-number variants produced no additional
manufacturer-origin electrical or retail cable wiring evidence. Repeated
encyclopedia claims and hobby-site summaries were not used as proof.

One physical-object lead is worth retaining:
https://www.rrauction.com/auctions/lot-detail/350693607310244-ibm-simon-personal-communicator-the-first-true-smartphone/
RR Auction, auction 731, lot 244, ended December 10, 2025, describes a Simon
lot including a sealed PC connectivity kit. This is a seller's description
of a particular object, not a verified IBM/BellSouth accessory specification.
The opened page supplies no identifiable kit part number, cable contents,
connector pin numbers, signal levels, or DTR/DSR wiring. The unit was listed
as untested. It is only a potential route to obtaining a label/instruction
sheet or inspecting an original accessory with the owner's authorization.

STOP CONDITION: the evidence boundary has not changed. ID010 and the COM1
mux/firmware handshake behavior are established above; production 33-pin
numbering/orientation, TTL versus RS232 levels at the connector, converter
placement, ID resistor values, and retail DTR/DSR/RTS/CTS/DCD wiring remain
unverified. Do not infer a passive cable or select a USB adapter from these
sources. Next meaningful hardware step requires an original accessory's
instructions/schematic or direct continuity/component/voltage inspection.
