# 原始研究文字：VERIFICATION.txt

来源路径：`work/analysis/rj11-incoming-20261017/VERIFICATION.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

RJ11 independent telephone number and native incoming calls
Verified 2026-10-17; local simulator network only

Deployment
  D:\MAMESIMON\mame\ibmsimon.exe
    SHA256 39EFFC93F73E83D2486098BC07AD2CA0B322366C0FC74A5F4969E6926F4A536B
  D:\MAMESIMON\amps-switch\Simon_AMPS_Switch.exe
    SHA256 C8F4FB5643865DF9FB1FE240F68E2313C6C2C1F59CE0136E76D5C8738129B5A9
  Existing Start_Simon.bat / Start_Switch.bat point to these files.
  Prior source and binaries are retained in before/.
  No ROM patch, user card, user NVRAM or configuration edit was made.
  All disposable test emulator and switch instances exited.

Behavior
  Mobile 1001..1999 and Wall Jack 2001..2999 are separate addresses.
  GUI shows both numbers plus Inserted/Unplugged jack state.
  The pair is allocated per connected transport session, not persistent
  across a new socket/switch restart. Unplug/reinsert retains the line number.
  Call the Wall Jack number when using RJ11; the old Mobile number still
  correctly requires the RF deck to be powered and registered.
  M J 1/0 describes actual cable presence, separately from M L 1/0 off-hook.
  Incoming line calls generate COM2 MSR RI, 2 seconds high / 4 seconds low.
  Native NAV generates its own ring sound and native PHONE displays Answer.
  Native Answer waits for a complete RI pulse, then sends AT#VLN=41.
  Native End sends AT#VLN=0. No forced RF call state or fake data carrier.
  RI falling edge latches 8250 TERI; MSR read acknowledges it. Modem-status
  IRQ requires guest IER bit 3 (original PHONE normally polls RI).
  A real wall-line call has no RF SAT obligation on its copper-line leg.
  All-copper calls allocate neither a radio channel nor SAT.
  The original periodic 500 ms PHONE maintenance delay is intentionally
  unchanged, as requested by the user. No short-tap buffering was added.

Native firmware evidence
  ROM_EVIDENCE.txt documents original NAV RI polling, native sound routine,
  PHONE Answer pulse wait and AT#VLN=41, and its RX-only IRQ3 handler.
  run-20261017-212313: synthetic external RI -> native Answer/In Call/End;
    screenshots, passive UART logs and audio.wav preserved.
  native-20261017-212450: actual candidate switch, registered fake RF1001
    calls real emulated Simon's line2002 while its RF1002 remains off.
    Native RI and Answer screen, AT#VLN41 -> C, PCM -> native End -> H PASS.
    Ringing voice phase ran at real emulator speed (boot was accelerated).
    No RF1002 registration and no SAT loss. Screenshots/log/audio preserved.
  outgoing-20261017-212425: actual candidate switch, native PHONE Talk and
    real in-band DTMF from line2002 -> RF1001. Caller ID is R2002; C/H and
    native End PASS, with RF1002 off and COM2 data carrier low throughout.
  Scripts: test_native_switch.py, test_native_outgoing.py, incoming.lua.

Preserved-function regressions
  ../rf-power-rj11-20261015/data-20261017-212218: PASS PMU active/inactive
    power tables; RF data shutdown; late CONNECT rejection; independent
    COM2 data survives RF cycling.
  ../rf-power-rj11-20261015/power-20261017-212221: PASS cold RF-off, two
    native power cycles, no unsolicited registration, stale RF frames ignored.
  ../rf-protocol-20261017-212336: PASS UART dial trailers, volume command
    retaining call, second call, and original incoming-answer sequence.
  Switch agent candidate regressions passed on isolated ports:
    amps-switch/test_transport.py --port 5767 --executable <candidate>
      Three voice directions; RI cadence (2.02s/4.00s); stable jack number;
      cancellation, release, unplug/disconnect, busy and RF isolation;
      pure wall-line PCM without SAT; 307200-byte transport backpressure.
    amps-switch/test_switch.ps1 -TestPort 5768 -Executable <candidate>
      Existing DTMF, pager and mail protocol regression.
    amps-switch/test_weber_gateway.py --port 5769 --executable <candidate>
      Existing local HTTP gateway, cancellation and concurrent-call checks.

Scope / limitations
  This is a virtual wall-jack/PSTN endpoint inside the laboratory switch,
  not a connection to public telephone service. GUI cannot physically lift
  Simon's receiver: use native Answer/Talk. Native ringing standby has no
  End/Reject button; do not invent one. Answer may wait for the next complete
  ringing pulse, matching the original firmware. Sleeping-PDA wake-on-RI
  was not separately asserted in this change.
