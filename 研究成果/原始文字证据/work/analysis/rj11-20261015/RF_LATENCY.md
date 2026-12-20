# 原始研究文字：RF_LATENCY.txt

来源路径：`work/analysis/rj11-20261015/RF_LATENCY.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

Independent RF touch-latency audit, 2026-10-15

Reproduction: own fake switch TCP 5772, original ROM, no RAM changes.
power-20261015-210356/ reproduces the root's fourth Phone Power click loss.
power-20261015-210548/ adds a full read-only dump and stack trace.

Exact sequence from io.txt:
  frame 8796, 125.662457: TX AD
  frame 8796, 125.670799: RX 64, 8.342 ms later
  frame 8800, 125.714286: pen down at 558,161
  frame 8800 onward: every coordinate byte consumed by BIOS F000:8408
  frame 8814, 125.914286: pen up
  frame 8814: FF FE FE release consumed by BIOS
  frame 8831, 126.162620: TX AE
  frame 8831, 126.170962: RX AE

During the entire click, foreground code is inside PHONE's PIT delay at
5184:10F7..1186. The pen IRQ is not blocked, RF responds immediately, and
the screenshot shows no prompt or disabled backlight.

Frame 8810 stack (SS=7664, BP=0F72, DS=6D3C):
  [BP+2]=3BE0, [BP+4]=5837, [BP+6]=01F4.
This is the return at physical 5BF50 and decimal 500 ms delay parameter.
Original disassembly at phone_code_disasm.txt:
  5BF3A..5BF43 send AD
  5BF47 mov ax,01F4
  5BF4A push ax
  5BF4B far call 5184:1133  (unconditional busy wait)
  5BF51..5BF5A send AE

The existing rf-latency-audit-20261003.md already documents this same
remaining original-software limitation. NAV uses current pen state from
INT33 AX=3, not accumulated click counters, so a whole short click inside
this synchronous 500 ms block is lost. It occurs about once per four
seconds during native standby audits. No faster AD reply can end it.

Do not fake RF CHECK errors, claim an RF idle state of 6C/6F, accelerate the
PIT, or stretch all touch input to hide the problem. Those would change
hardware semantics or earlier timing results. This is distinct from the
fixed RJ11 semicolon-dial timeout. Broad UI latency is not fully fixed.

The regression runner accepts environment SIMON_FINAL_POWER_TAP=8900 to
separately validate the two actual power cycles outside that known ROM
maintenance interval. The original 8800 failure remains preserved above.
