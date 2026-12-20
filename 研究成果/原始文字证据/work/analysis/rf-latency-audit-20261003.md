# 原始研究文字：rf-latency-audit-20261003.md

来源路径：`work/analysis/rf-latency-audit-20261003.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# RF latency audit, 2026-10-03

This is an observational audit. No guest application or ROM patch was used.

## Reproducible standby test

Run `run_rf_latency_probe.ps1 -RunName NAME -Networked` from this directory.
The runner uses its own work/cfg/nvram/log directory and an isolated switch on
TCP 5681. Lua boots, dismisses the clock notice, measures three 86 ms digit
touches with the phone off, powers the phone, then tries ten jittered 86 ms
digit touches. It logs UART traffic, dial-buffer changes, and sampled PCs.

| Measurement | Before fixes | New binary, 2026-10-03 10:56 |
| --- | ---: | ---: |
| AE readiness queries | 8 | 8 |
| AE responses | 0 | 8 |
| Late POST/reset loops | 5 | 0 |
| Short phone-on touches accepted | 7/10 | 9/10 |
| AD-to-response first character time | about 14 us | about 8.35 ms |

Before: `rf-latency-network-jitter-baseline/rf-latency.txt`.
After: `rf-latency-network-fixed/rf-latency.txt`.
The `-ExpectHealthy` flag deliberately fails the new run's all-ten-touch
criterion. The RF timeout/reset assertions pass; the remaining lost click
must not be presented as fixed.

The remaining lost click (frame 6324, about 90.343 seconds) is wholly inside
the native `AD; delay(500); AE` standby audit, 90.286564 to 90.786731 seconds.
Other accepted short touches appeared in the dial buffer about 171 ms after
the down transition. Baseline lost clicks also overlapped real BIOS RF reset
loops, which no longer occur after the initial phone power-on.

## Native standby audit

`phone_code_disasm.txt` uses physical addresses with PHONE code at 51840h.

- 5BCF8 is a PHONE background status routine.
- 5BE44 calls timer 5A20F with 24h ticks. It uses INT 1Ah BIOS time, about two
  seconds per phase. Two phases make approximately a four-second audit cycle.
- 5BEF3 requires status byte +2 bit 1 (RF deck powered).
- 5BF07 skips if status byte +9 is nonzero. This is a CHECK fault code, not a
  spare readiness field: BIOS F8235 stores raw 5Bh..5Fh there; PHONE diagnostic
  strings say `RF DECK SENT CHECK 0 STATUS` through `CHECK 4 STATUS`.
- 5BF15/5BF23 also skip in RF states 6Ch or 6Fh.
- 5BF43 sends AD. 5BF47 unconditionally pushes 01F4h and calls 5184:1133,
  the C-runtime PIT delay. No RF reply can shorten this 500 ms wait.
- 5BF5A sends AE and sets phase byte DS:8B05.
- The next timer phase calls receive up to 20 times with 10 ms delays. Without
  an AE result it calls INT 15h/A004h and prints `Repowering on the rf deck.`
- BIOS FB715 and FB727 are the long reset pulse delay loops.

The successful unconditional idle AE response fixes a genuine missing deck
response. It does not remove the native 500 ms maintenance pause.

## Native pen state is not an event queue

- BIOS F83F2 IRQ6 consumes one port-0170 byte per interrupt.
- FF + two 16-bit raw coordinates is pen-down data; FF FE FE is pen-up.
- F84B0/F84FE cache unchanged raw coordinates, avoiding duplicate scaling.
- F854F only fires the down callback when EF00:B9 changes from zero to one;
  repeated stationary packets do not generate repeated down callbacks.
- F8577 clears current down state and increments INT33 click counters.
- INT33/AX=3 returns current state and coordinates. AX=5/6 can retrieve click
  counters, but NAV's poll at physical 488C8 uses AX=3 and stores the current
  state in DS:6051. Its widget hit-testing therefore misses a whole short click
  that occurs while its synchronous foreground code is blocked.

Reducing the 200 Hz stationary report rate may reduce interrupt load, but is
not an evidence-based fix for these missed clicks. Artificially extending all
pen presses or changing PHONE code would conceal the observed behavior.

## Incoming Answer delay: native ringing blocks foreground redraw

Parent's `duplex-phone-20261003-110122/unit1/events.tsv` records incoming at
frame 5548 and Answer label at 6033 (6.93 seconds including an overlapping
standby audit). Its PC histogram is dominated by NAV's delay and tone loops:

- 3BBB:1CC9 / 1Dxx = physical 3D879 / 3D8xx PIT delay routines.
- 4164:2E16 = physical 44456, the PIT channel-2 tone loop.
- NAV ring routine 442E2..443EC selects four repetitions of 250 ms at 1600 Hz
  and 250 ms at 1200 Hz (2 seconds), followed by 45 x 100 ms (4.5 seconds).
- It polls current pen state between chunks, but does not run PHONE's label
  refresh during that cadence.
- 43C51 tests `*DS:558D & 1`; initialization at 46BFE..46C0C maps this pointer
  to RF status +12 = EF00:A2. A7 sets this bit and the incoming event bit in
  EF00:94. A7 is itself the ring trigger; delaying 6A after A7 does not remove
  the blocking cadence.
- A8 is not a safe cadence-off signal: it also sets EF00:92 bit 10, which leads
  to the native missed-call path.

The BIOS can invoke an RF callback at EF00:476 when EF00:4A4 intersects the
event word EF00:94 (F83BD). Inspect callback installation and ordering before
considering changes to native incoming notification semantics.

## Additional concrete UART omission to verify

COM1 currently returns LSR 60h immediately and has no transmit-empty interrupt
model. BIOS INT15/A001h at FB630 calls FBA64 to queue/flush 18h, digits, 89h,
then FB633..FB63C queues a 1Ah/1Bh trailer after the flush. There is no second
FBAA6 flush in this path. On a real UART, outstanding transmission keeps THRE
interrupts active and drains the trailer. The instantaneous-empty HLE can
disable THRE too early and leave the trailer pending until another receive
interrupt reaches F838B. This could explain delayed originate completion;
adding a fictitious 89h acknowledgment is not supported by the BIOS path.

COM2 already has modeled TX-empty/THRE state and a character timer. COM1 should
be investigated and implemented with equivalent hardware semantics, then the
originating 89h-to-1Bh timing and duplex call regression should be remeasured.

## COM1 TX model retest (11:07 build)

`run_rf_latency_probe.ps1 -RunName network-tx-fixed -Networked -ExpectHealthy`
again records 8/8 AE responses, zero late POST resets, and 9/10 short touches.
Thus the THRE change has no observed idle IRQ/performance regression; the one
missed touch still coincides with the native unconditional 500 ms audit wait.
The callback mask and pointer are all zero in both the old full-memory dump
and the parent's live duplex `CONTROL_STATE` records. PIT waits preserve IF
outside their short counter-read critical sections, but have no RF event
condition allowing an early return.

## Major native protocol correction: 70h,13h is volume, not SEND

All production PHONE writes of a 70h prefix are followed by DS:056Eh + 10h:

- 55F36..55F46 performs this after entering the in-call window.
- 5BB86..5BB97 performs it after powering/configuring the RF deck.
- 5C8CD..5C8E9 increments DS:056E up to 7 and sends the same word.
- 5C93D..5C959 decrements DS:056E down to 1 and sends the same word.
- 5D6D1..5D6E1 is the corresponding settings/test path.

Therefore 70h,13h is volume level 3, and 70h,17h is volume level 7. Interpreting
them as SEND and END is unsafe: dialing happens only after the unrelated
in-call volume initialization, and increasing volume to maximum can hang up.
The production native originate operation is INT15/A001: 18h + ASCII digits
+ 89h + 1Ah/1Bh. It must be recognized as a complete transaction, just as the
89h + 1Ah/1Bh frame without a number while alerting is the native answer.
Release is INT15/A003, the separate 88h command already handled by the driver.

There is no 89h ACK wait in the BIOS. After the originating INT15 returns,
PHONE enters its in-call UI and waits at 55E05..55E72 for state progression
with up to five AD/500 ms/AE/500 ms iterations, then finally emits the volume
word. Waiting until that word to initiate the network call reverses cause and
effect. Parent was notified; no firmware modification is needed.

Both native Answer trailers have direct BIOS evidence. INT15/A002 at FB646
queues 89h, then FB64B sets AL=1Ah; FB64D compares DX to 1 and increments AL
only when it differs, producing 1Bh. FB654 queues the selected trailer.
PHONE's call at 5B73F..5B767 derives DX from DS:056C bit6. The RF deck parser
must accept 89h+1Ah as well as 89h+1Bh while awaiting an answer.

## Final executable regression evidence (11:25 build)

`run_rf_protocol_regression.py` produced
`rf-protocol-20261003-112921/result.txt`: PASS. The isolated fake cell site
used TCP port 5685. Boot was accelerated; the protocol phase ran throttled at
speed 1. Frames were sent through the emulated COM1 transmit register, with
no guest-memory writes or firmware patches.

- Both complete 18h + `1002` + 89h + 1Bh transactions yielded `O 1002` in the
  same socket receive iteration as the trailer (measured 0.000000 seconds).
- After the network returned C, BIOS state 6Bh and off-hook remained stable.
- Sending 70h,17h preserved the established call and emitted no H.
- Sending 70h,12h before the second originate did not prevent dialing.
- After network R, sending 89h,1Ah emitted A and established stable 6Bh/off-hook.
- Across the test there were two originates, one answer and zero unexpected H.

These are UART-layer assertions, not proof of native side-key UI behavior.
The separate fully original-speed native-input run in
`rf-originate-volume-20261003-112105` successfully dialed 1002 and reached
stable 6Bh/off-hook through native touch input. However four 200 ms Up input
presses produced no volume RF frames, so the intended native-side-key/max-volume
test was recorded as FAIL rather than replaced with guest-memory injection.
Its fixed PHONE data address may also become stale when the application is
reloaded; resolving side-key native behavior remains separate follow-up work.
