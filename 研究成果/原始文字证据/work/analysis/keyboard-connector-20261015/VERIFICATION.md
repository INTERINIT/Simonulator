# 原始研究文字：VERIFICATION.txt

来源路径：`work/analysis/keyboard-connector-20261015/VERIFICATION.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

External XT keyboard and PC Cable research -- 2026-10-15

Built production executable:
D:/MAMESIMON/mame/ibmsimon.exe
SHA256 85BAFF2719557E5BFB9A0B6A6DC68B6F59930DF31F8F0630D5846F201E651341

Changed source:
mame/src/mame/ibm/simon.cpp
mame/src/mame/ibm/simon_kbd.h
mame/src/mame/ibm/simon_kbd.cpp
mame/src/devices/machine/pckeybrd.cpp (clear held-key state on reset)

Removed driver GENERIC_KEYBOARD and direct BDA ASCII injection completely.
One live External Connector setting: None / XT keyboard (default) / RJ11.
XT model leaves accessory ID straps open; see evidence limitation below.
Normal boot remains Navigator; only regression automation explicitly exits NAV.
No user card, switch instance, original ROM, or existing user configuration changed.
No Git commit or push performed. All test emulator processes exited normally.

PASS original BIOS instruction test (prove_rom_irq1.py):
make/break, Shift+A, Ctrl+C, Enter, E0 Left, INT16 and PPI ACK.
This is an isolated Unicorn I/O fixture, not an end-to-end machine test.

PASS actual MAME + original ROM + disposable SMTS card integration:
run-20261015-203415/events.txt
Default cold boot; native touch clock-dismiss/MobileOffice/SMTS/Exit NAV;
echo XT_OK; unplugged input blocked; reconnect then echo REPLUG_OK.
I/O trace observes original F000:A64A keyboard handler reading scan codes.
Test reads guest memory for assertions; never patches it.

PASS hardware boundary fixture:
boundary-20261015-203434/events.txt
Both cross-configuration save/load directions; no phantom keyboard;
F7-F10/PgUp/PgDn have no duplicated external-keyboard host bindings;
make/break; short clock inhibit retains queued scans, long inhibit produces AA;
full latch blocks three queued scans; repeat reads do not ACK;
ACK drains scans in order; pending latch + queue save/load preserves order.
This isolated fixture suspends its CPU via PMU I/O and controls the registers.
It is not a physical VG230 timing measurement or a full NAV session.

PASS actual MAME native Phone Power smoke with empty card slot:
phone-final/phone-on.png -- RF idle 64h, normal accessory value 7, Phone Is On.
This is a standby smoke check, not a repeat of all AMPS calling tests.

KNOWN LIMITS / RESEARCH:
Patent ID0..2 ordering and production service manual/ROM behavior conflict.
Applying the patent keyboard strap diagram literally gives ROM value6, which
selects service-card boot and fails normal startup with empty/nonbootable cards.
Do not relabel guessed ID3 as verified. Default is an explicit unstrapped XT
adapter model, not a claim of emulating a verified retail keyboard accessory.
Clock rate/gap/reset threshold and DATA receiver flow control use XT protocol
modeling; original accessory microcontroller firmware/timing not reproduced.

PC Cable is external COM1, not a charger/dock assumption and not AMPS/COM2.
ID010 resistor identification, mux172 bit2, and REMSERV DSR requirement confirmed.
Production connector pin numbering/orientation, voltage, level conversion,
resistor values and retail modem-control wiring remain unverified.
No safe physical DIY cable diagram is claimed, and the external PC serial
transport is not yet implemented in MAME. See SimonSuite/docs/HARDWARE.md.

Backup of prior executable/source: before/.
