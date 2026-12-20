# 原始研究文字：background-strips.txt

> 早期记录，当前状态以专题汇总为准

Native Navigator borderless white background strip
=================================================
2026-10-10, read-only ROM / original NAV.EXE research

Confirmed: stock background strip ID 24h is pure white, with no border.
Use 24h in the normal 40-byte background-strip list for an edge-to-edge
full-screen reading area. Keep 02h for the existing framed normal view.
No custom bitmap or extra LCD writes are required.

Resource name correction: the original resource string is ".bgd", not ".bgi".
NAV load-image E9F5h contains ".bgd\0.icn\0". The existing BGI terminology in
notes refers to this same stock background resource.

Primary evidence
----------------
Unmodified local simonbios.bin:
 - background directory F000:0010, four bytes per entry (relative offset,size)
 - entry 24h at F000:00A0
 - compressed data F000:12D5, 12 bytes
 - decompressed header 02 00 C8 00 00
 - following 400 pixel bytes are ALL FFh
 - trailing 00h is outside the 400 pixels
This is two bytes per row by 200 rows in the original rotated bitmap format,
which is a 200-pixel-wide, 16-pixel-high strip in Simon portrait coordinates.

Do not mistake the header for six bytes:
NAV load-image E264h and E268h read two words (byte width and row count),
E26Ch reads one mode byte, and pixel data begins at +5. Treating it as +6
incorrectly includes the terminating 00h and makes this strip seem impure.

Same-frame original NAV runtime evidence:
work/analysis/native-control-catalog/capture-extra/filer-card-memory-1m.bin
resident NAV data base 4A310h, DS:5595 far pointer = F000:0010 (backgrounds),
DS:5591 = F000:2145 (icons). NAV renderer 602A..60C7 reads each of the 40
background IDs, decompresses its stock strip, and draws it at index*16.

No product source or card was changed in this read-only task.
