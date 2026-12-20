# 原始研究文字：pce-input-research.txt

来源路径：`work/analysis/native-control-catalog/pce-input-research.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

Original Simon PCE input: empty-file rejection and keyboard automation
2026-10-10. Read-only reverse engineering; no original ROM/PCE edits.

Binary evidence
===============
work/analysis/simonweber-ui/PCE2.EXE is the unpacked original PCE.
MZ header = 1600h bytes. Addresses below are load-image offsets, not file
offsets. PCE's data segment starts at load offset 9900h.

Parameter /M is NOT a read-only switch or a byte-sized input capacity:
357Bh parses command arguments; switch table 3831h maps M/m to 3689h.
3689h..369Ah calls atoi and stores the WORD result in DS:0C98h.
3B54h..3D3Eh uses that value when splitting text input lines. /M96 does
not truncate to a byte or disable typing. /B clears the edit-enabled bit
at 3681h; the browser does not pass /B.

Why an empty field made every key produce the forbidden sound
============================================================
5B46h..5CBCh builds the title and separator text nodes, setting each
node's +0Ch to 0 and +0Eh to 0FFEh (a deliberately noneditable range).
The file reader at 388Bh..3B53h adds editable content nodes only after
reading a line. Empty EOF at 3D1Fh..3D36h returns 0Fh without a content
line. Thus an empty *zero-byte file* leaves the caret on the title node.

Character insertion 4727h calls 5FBEh at 475Dh. The latter checks the
current caret (DS:3F06h) against node+0Eh lower / node+0Ch upper bounds.
An out-of-range caret returns 10h or 11h; 4766h..477Ah produces the
220-Hz / 125-ms forbidden sound, then refuses the character.

Read-only actual runtime confirmation:
- simonweber-ui/empty-form-211546/native-editor-after-a-memory.bin
  PCE DS physical base 5B140h, current node 6BFC4h, text "Field value ",
  caret=0, (upper,lower)=(0,4094). A real key press cannot edit the title.
- simonweber-ui/empty-form-211734/native-editor-0-memory.bin
  After the caller writes CRLF, current node 6C254h contains " ",
  caret=0, (upper,lower)=(4094,0): a genuine editable empty line.
- same run native-editor-after-a-0-memory.bin: text "a ", caret=1.

Compatible fix: terminate handoff text with CRLF, including empty fields.
Keep PCE unmodified and strip its line terminator on browser readback.
Root implemented that caller-side fix; the UI agent tested empty normal,
fullscreen, and repeated field editing. No fabricated memory state needed.

Standard keyboard, genuinely touched
===================================
Original PCEMSG.@US at 08BFh explains Standard / PredictaKey / Number Pad.
Standard is the horizontal QWERTY layout, even while MAME stays portrait.

Read-only detection: locate exact string
"Personal Communicator Note Pad/Editor Version 1.02"; its first location
minus CB94h is PCE DS base. Verify paragraph alignment and DS:D22h equals
the segment. DS:D20h is the current keyboard template selected by
553Ah..56A6h:
  204Ch standard lowercase; 28F4h shifted; 319Ch caps lock;
  11BAh/1512h PredictaKey; 186Ah Number Pad; 1C4Ah navigation.

Native pen (long axis, reversed short axis) sequence:
PredictaKey Menu (342,176), Keyboards (195,100), Standard (195,100).
Use real release between touches and allow each native menu to repaint.
The test holds 14 frames, waits 210 frames per menu, 70 per typed key.
Standard key centers: long=31+48*column (zero-based), short by row:
  "1234567890":78; "qwertyuiop":105; "asdfghjkl":132; "zxcvbnm":159.
Done=(607,186), Bks=(607,78), Shift=(31,186), CapLk=(79,186).
Do not rotate these native coordinates according to the visible layout.
Do not capture screenshots, memory dumps, or key-coordinate logs containing
real credentials. The regression samples here contain fake input only.

Reusable host test helper: cards/simonweber/test_pce_keys.lua.
find_pce(mem), mode(mem,base), standard_steps(mode), ascii(character).
standard_steps produces real-touch positions, not immediate/injected input.
The caller must schedule them, then confirm mode=='standard' before typing.

Regression results
==================
test_editor.py --keyboard-probe (run weber-editor-20261010-212235-16000):
  Original PCE Standard typed literal fake "abcxyz019" through pen inputs.
  Done restored WEBURL.TXT with exactly that prefix (host FAT12 checked).
  MENU remained interactive. Reopening PCE retained Standard selection.
  A second Done completed before MAME exited, so the source file existed.
test_editor.py --type-a (run weber-editor-20261010-212256-14068):
  Original PredictaKey entered lowercase a; native Done saved the change.
test_editor.py no typing (run weber-editor-20261010-212310-12824):
  Original offline automatic visit still times out normally and returns to
  an interactive MENU. The long RF wait is not an editor freeze.

PCE starts a loaded document with its caret at the beginning. Prefixing a
fake URL deliberately fails URL validation (error 06); this is not a
keyboard error. The test asserts edited content rather than network success.
PCE temporarily converts/deletes an open data file into its own state file;
always press Done before terminating a test if the plain filename is needed.
