# 原始研究文字：NATIVE_VERIFICATION.txt

来源路径：`work/analysis/rj11-incoming-20261017/NATIVE_VERIFICATION.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

Native wall-jack incoming verification, 2026-10-17

No source/ROM/guest RAM changes were made by this test agent. All instances
use private cfg/nvram directories, no PC card, TCP port 5772, hidden process
creation, skip_gameinfo and noui_active. All emulator instances exited through
machine:exit(); the harness stopped only its own disposable switch process.

ROM evidence: ROM_EVIDENCE.txt
Passive UART/native-pen harness: incoming.lua
Fake-transport runner: test_incoming.py
Real-switch end-to-end runner: test_native_switch.py

1. Fake transport, native firmware, completed successfully

  run-20261017-212313/
  - Cold boot with RJ11 adapter: RF power stays 0, only M J 1 sent.
  - RI 2 seconds high / 4 seconds low produces the original ringtone and
    native Answer button (ring-first.png), not a fabricated RF call.
  - Native Answer pressed at frame 9500 during an RI-high interval.
  - MSR falls from 70h to 34h (TERI), then 30h at frame 9610.
  - Frame 9611: original PHONE sends AT#VLN=41, no preceding #VLN=0.
  - M L 1 then voice samples; answered.png is native In Call / Using Wall Jack.
  - Native End pressed at 11000; frame 11019 sends AT#VLN=0 and M L 0.
  - RF power remains 0 throughout; End restores Talk at idle.
  - Native ringing is audible in audio.wav: 48 kHz mono RMS ~854 at
    emulated 117.5..118.5s, ~851 at 123.5..124.5s, ~844 at 129.5..130.5s.
    The intervening 120..122s, 126..128s, 132..134s windows have RMS 0.

An earlier boundary probe (run-20261017-212201) intentionally ended the fake
cadence just after a late Answer click. Original PHONE then waited eight
seconds for the next RI rise. This is firmware behavior, not a transport
timeout. A continuously ringing real switch avoids that artificial setup.

2. Actual candidate switch + registered RF caller + original PHONE

  native-20261017-212450/
  Candidate SHA256:
    C8F4FB5643865DF9FB1FE240F68E2313C6C2C1F59CE0136E76D5C8738129B5A9

  - Fake RF caller connects first as mobile 1001, sends N and receives profile.
  - Real MAME connects as mobile 1002, attaches independent wall jack 2002.
  - Its phone RF power stays off; there is no RF registration for mobile 1002.
  - At native-ready frame 7600 emulation returns to real-time throttling.
  - RF peer sends O 2002; switch assigns RF channel 354 / SAT 5970 to caller.
  - RI appears at frame 7630; ring-first.png shows native Answer while RF off.
  - Answer click frame 8050; next RI falling edge 8180 leads immediately to
    AT#VLN=41 in that same frame and a switch C conversation event.
  - answered.png shows native In Call / Using Wall Jack / Flash, Clear, End.
  - End click 8700; frame 8719 sends AT#VLN=0; caller receives H.
  - ended.png shows ordinary Phone / Using Wall Jack / Talk.
  - 4424 caller audio frames observed including network ringback/voice;
    RF caller SAT heartbeats were maintained, with no SAT lost log entry.
  - Native PHONE state snapshots: power=0 always, offhook=1 only in call.
  - switch logs show conversation/release under 2002, not mobile 1002.

Caller transcript:
  V 1001
  D 1 334 6000
  S HOME1 6 Simon AMPS
  TX O 2002
  D 1 354 5970
  C
  H

3. Limits and intentional exclusions

The original incoming Phone screen exposes Answer, Redial, 911, not an End
or Reject button. End is available only after Answer. No invented reject
control, synthetic key press, cellular event, or text RING is needed.
PDA suspend/wake via modem RI was not added or tested in this subtask.
