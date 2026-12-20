# 原始研究文字：VERIFICATION.txt

来源路径：`work/analysis/rf-power-rj11-20261015/VERIFICATION.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

Simon RF power / RJ11 voice correction, 2026-10-15

Installed files
  D:\MAMESIMON\mame\ibmsimon.exe
  SHA256 BCE7F11087A4D5CE207EBC1201F421BED98DD283A0C82F1DFE8919A1DB939C97
  D:\MAMESIMON\amps-switch\Simon_AMPS_Switch.exe
  SHA256 FFB245A9E557064DFA9C1238DEED639245EC2BC89C22AD13C40CE26C3D484FA2
Existing startup scripts are unchanged. Before copies are under ./before.
No user card image, config, NVRAM, ROM, or active user process was changed.

RF power
  Transport attachment only provisions the virtual NAM number (V).
  Native RF 7F requests N registration, followed by SID/channel and operator.
  Local boot/POST traffic is no longer forwarded as RF network traffic.
  8C or active PMU VP7 power removal unregisters with F 0. Late RF network
  packets are ignored after power-off. Disabled clients cannot call/be called
  or receive pages. N is idempotent until F 0.

RJ11 hardware power path
  The original BIOS INT15/A005 cuts VP7 in C6/C7/C8/C9; it need not send 8C.
  Only the table selected by the current PMU state drives the supply.
  Restoring supply does not register: native 7F remains necessary.
  Native hotswap passed at ../rj11-20261015/hotplug-20261015-211801:
    phone on -> insert RJ11 -> acknowledge original switch notice -> RF off
    Phone Power shows its original unavailable explanation and stays off
    unplug RJ11 -> still off -> explicit Phone Power -> registers again
  Wire assertions: two N, one F 0, two profiles; no 7F while wall jack selected.
  The UI is unmodified. Pending confirmation retains the old mode until OK,
  matching what the original firmware actually requests.

RJ11 voice dialing
  Native PHONE sends AT#VLN=41 and ATM2X1DT<digit>;.
  A trailing semicolon now generates actual DTMF and returns OK after tone
  completion, rather than originating a data connection and timing out.
  AT#VLN=0 releases the line. DLE/ETX before ATZ is consumed as a voice abort.
  M L controls the independent virtual line; M V Y transports its PCM.
  Switch decodes in-band digits, including repeated 0, and calls a registered
  virtual mobile after two seconds of interdigit silence. RF and wired PCM
  and state notifications remain separate. Only the RF endpoint needs SAT.
  Native Talk -> 1001 -> End and recorded frequencies were checked in
  ../rj11-20261015/run-20261015-210002 (697/1209 and 941/1336 Hz).
  End-to-end native MAME -> candidate switch -> RF peer passed in wired-*.
  This is a virtual wall line to a virtual Simon, not a real PSTN connection
  or a newly implemented physical modem modulation layer.

Data/power boundary
  test_data_power.py / data-20261015-211845 passed:
    inactive PMU table edits do not cut an active RF supply;
    active VP7 removal cuts it; 7F cannot bypass a missing supply;
    supply restoration alone does not register;
    RF-originated data uses O, COM2-originated data uses M D;
    RF off clears cellular carrier/DCD/online state;
    delayed CONNECT after cancelled cellular dial is ignored;
    independent COM2 data is not cancelled by RF power changes.
  This is a UART hardware fixture, not an assertion about a full native Mail UI.

Regression
  Native UI power cycles and deliberately stale profile/call packets:
    test_power.py; power-20261015-211311 passed before the VP7 extension;
    final power-20261015-211913 passed after the VP7 extension.
  Native wall-line DTMF, RF peer answer, maintained SAT, native End:
    test_wired.py; wired-20261015-211311 passed before the VP7 extension;
    final wired-20261015-211913 passed after the VP7 extension.
  Existing UART originate/answer/volume regression:
    ../rf-protocol-20261015-211416/result.txt PASS (before VP7 extension).
  Switch isolated ports 5767/5768/5769 passed RF gating, calls, busy,
  DTMF, pager, mail relay, PCM/backpressure, and local HTTP gateway regression.

Deliberately retained original behavior
  PHONE's AD; delay(500); AE audit occurs about once every four seconds.
  A short touch wholly inside that half-second can be lost because NAV reads
  current pen state, not a queued click. RF reply already arrived in 8.34 ms;
  the fixed delay is not a UART timeout. See ../rj11-20261015/RF_LATENCY.txt.
  User explicitly selected preservation of the original behavior.
  No ROM patch, PIT acceleration, fake RF fault, or extended-touch buffer was
  introduced. Do not claim that this native maintenance pause was eliminated.
