# 原始研究文字：VERIFICATION.txt

来源路径：`work/analysis/rj11-20261015/VERIFICATION.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

RJ11 original PHONE.EXE integration -- 2026-10-15

Baseline failure reproduced with old production executable:
  run-20261015-205256/error.log
  run-20261015-205256/later.png
  ATM2X1DT1; was sent four times and original ROM showed its error about
  trouble sending standard phone tones. The semicolon identifies voice
  dialing that must return to command mode, not establish a data carrier.
  Bare Talk without entering a digit used AT#VLN=41 and already succeeded.

Updated executable verification:
  run-20261015-205854/ -- native 14-frame taps, no switch attached
  run-20261015-210002/ -- same test with 48 kHz mono audio recording
  Explicit separate touch wakes backlight before dismissing the clock notice.
  Another touch acknowledges the original wall-jack routing notice.
  Talk, 1, 0, 0, 1, End all operated using unmodified PHONE.EXE controls.
  digits.png shows In Call, Using Wall Jack and 1001.
  later.png shows Phone / Talk standby after End.
  No direct guest RAM writes, synthetic call-state injection, user instances,
  user media, or production settings were involved.

Command evidence:
  DLE ETX + ATZ initializes once rather than failing and retrying ATZ.
  Talk: AT#VLN=0 then AT#VLN=41.
  Dial: ATM2X1DT1;, ATM2X1DT0;, ATM2X1DT0;, ATM2X1DT1; exactly once each.
  Each command receives OK after approximately 13-14 frames (190 ms).
  End: AT#VLN=0.
  Audio analysis observes 697+1209 Hz for 1 and 941+1336 Hz for 0.
  verify_trace.py checks the observed command sequence and recorded audio.

Latency caveat:
  Earlier short-touch failures were caused by test timing after backlight
  timeout; a first touch wakes it without dismissing the clock dialog.
  With this separated, 14-frame (0.2 second) taps were sufficient throughout.
  This does not prove all reported cellular-mode responsiveness issues fixed.
  Idle wall-jack path polls COM2 MSR, but does not continually reinitialize AT
  or consume operator profiles; initial monitor showed no COM1 traffic.

Limitations:
  This validates original UI, voice tone synthesis and modem completion,
  not a physical RJ11 cable or end-to-end PSTN switching/audio counterpart.
