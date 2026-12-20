# 原始研究文字：incall_trace_20260823.md

来源路径：`work/analysis/incall_trace_20260823.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# IBM Simon active-call loop trace (2026-08-23)

## Test

- Clean switch and two clean MAME instances (1001 and 1002).
- Call: 1001 -> 1002; 1002 answered using the native `Answer` button.
- Switch received `A` immediately and reported the call connected.
- PHONE.EXE was traced at its AD audit and Phone-In-Use state-machine branches.

## Runtime layout

- PHONE.EXE code segment: `5837h`
- PHONE.EXE data segment: `6D3Ch`
- `Phone In Use` state-machine entry: `5837:3BC1` (physical `5BF31h`)

## Observed transition

1. Incoming page progressed through BIOS RF states `66h`, `6Ah`, then Conversation `6Bh`.
2. Before connection, the last received RF byte progressed from `A7h` to `0Fh`.
3. After connection, every sampled Phone-In-Use entry showed:
   - BIOS RF state = `6Bh`
   - PHONE.EXE audit latch = `00h`
   - last received RF byte = `0Fh` (unmuted audio path)
4. The switch and the MAME driver both remained in the connected/call state, but PHONE.EXE repeatedly rebuilt its call UI.

## Conclusion

The loop is not caused by the host switch dropping the call, a delayed Answer packet, loss of the initial `6Bh`, or the mute query. The missing transition is inside the emulated Mitsubishi/Motorola handset-to-RF-deck protocol.

PHONE.EXE explicitly bypasses its Phone-In-Use audit when the BIOS RF state byte is `6Ch` or `6Fh`. The current driver returns `6Bh` for the post-connect `70h 13h` off-hook/voice-path command. This leaves PHONE.EXE permanently in the transition path, causing the rapid idle/in-call redraw loop.

The next controlled experiment should map `6Ch` and `6Fh` in the BIOS receiver and change only the active-call `70h 13h` response to the appropriate state. Do not change the initial switch Conversation indication: the first connected indication must remain `6Bh`.

## Files

- `incall_trace_20260823_error.log`: complete traced callee MAME error log.
- `incall_trace_20260823_debug.log`: debugger setup/output.
- `trace_incall_audit.cmd`: reusable debugger breakpoint script.
