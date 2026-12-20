# 原始研究文字：HOTPLUG_POWER.txt

来源路径：`work/analysis/rj11-20261015/HOTPLUG_POWER.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

RJ11 connector RF power gating audit, 2026-10-15

Before hardware-power fix:
  hotplug-20261015-211350/checks.txt and corresponding PNG/RAM snapshots
  Native firmware first asks: Touch OK to turn off the cellular phone and
  use the wall jack instead. This is confirmation, not immediate hot-plug
  power loss. On confirmation it displays Using Wall Jack.

Pressing Phone Power in that mode already produces the original modal:
  The Phone Power button doesn't do anything when you use the wall jack.
No RF power-on byte 7F is transmitted. It is not necessary to replace the
widget or intercept the host touch to implement the original behavior.

The missing hardware path:
  At frame 7023, after original confirmation, BIOS writes
  VG230 C6=7F, C7=7F, C8=7F, C9=70.
  No 8C power-off command is transmitted on COM1.
  Native BIOS status EF090 clears from FF 64 06 ... to 00 00 00 ...
  but the prior driver's m_phone_power stays 1, so the amber light and
  network registration remain incorrectly alive.

This is BIOS INT15/A005, physical FB737..FB78F. It clears bit7 of all four
PMU power tables and clears native RF status/event fields. INT15/A004 at
FB6C6..FB70D sets bit7 of all four power tables before pulsing RF reset.

VG230 General Description, PMU PWR registers C6-C9:
  C6=ON, C7=DOZE, C8=SLEEP, C9=SUSPEND.
  Bit7 controls VP7/VPRAM output according to the active state.
Thus Simon uses this power-control output for the RF supply. This hardware
mapping follows both original BIOS directions, not a guessed GPIO number.

Correct model separation:
  Active power-table bit7 falling cuts RF power and its bearer/registration.
  Writes to inactive-state tables should not cut the currently active rail.
  Raising the supply is not AMPS registration; only native 7F starts that.
  Cutting the hardware supply must not invent an 8C serial acknowledgment.

After removing the adapter, native BIOS accessory ID returns to 7 and RF
stays off. Only an explicit native Phone Power operation should issue 7F
and begin a new registration. test_hotswap.py on isolated TCP 5772 asserts
these state changes and leaves production settings/media untouched.
