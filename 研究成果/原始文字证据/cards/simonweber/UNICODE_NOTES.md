# 原始研究文字：UNICODE_NOTES.txt

来源路径：`cards/simonweber/UNICODE_NOTES.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

Optional Chinese rendering core (not currently enabled in the browser)
====================================================================
The live browser remains ASCII/NAV-font based. Neither weber_main.asm,
weber_ui.inc, weber_html.inc nor test_html.py was changed by this component.
Do not present this as a completed Chinese webpage renderer or input method.

Files
-----
 weber_unicode.inc       8086 UTF-8/width/card-font/native-glyph helpers
 build_unicode_font.py   reproducible, optional font-asset builder
 test_unicode.py         real8086 tests, including unchanged NAV blitter code
 unicode-font/SWCJK16.FNT    912448byte card font
 unicode-font/SWFONT.TXT     required license/attribution notice for that font
 unicode-font/provenance.json upstream URLs, fixed hashes and transformation

The font is named SimonWeber CJK Subset, based on GNU Unifont16.0.04 under
SIL OFL1.1. It has six Unicode ranges:2000..206F,3000..303F,3400..4DBF,
4E00..9FFF,F900..FAFF,FF00..FFEF. Slots are32bytes, native-oriented16x16.
The original16pixel glyph is expanded exactly2x for32pixel display. A full
font engine is neither linked nor installed. Roman text continues to use
Navigator's original fonts.

Build / test
------------
 python cards/simonweber/build_unicode_font.py --download
 python cards/simonweber/test_unicode.py
Subsequent builds use cached, hash-checked sources without --download.
The builder never changes the browser executable, ROM, or any card image.
To provision an explicitly enabled future card, place SWCJK16.FNT and
SWFONT.TXT in its root. Keep provenance and licenses with source releases.

Sources are fetched over certificate-verified HTTPS. On the current host,
Python's certificate store did not trust the server chain; downloads were
instead performed with PowerShell Invoke-WebRequest using Windows trust,
then checked against the pinned SHA256 values. TLS verification was NOT
disabled. If needed, download the URLs in provenance.json into the builder's
cache directory using a trusted system client, then rerun without --download.

Near-call API, CS=DS and DF=0
-------------------
Include weber_unicode.inc once before the UI object table/scratch. Requires
nav_serv, web_service, web_zoom and weber_ui_glyph_width from the host UI.
It adds about2.2KB of code/data including a32entry,1088byte glyph cache;
 test wrapper plus128byte input/output buffers is about2.6KB.

weber_utf8_decode:
 DS:SI is the next input byte; BX is the exclusive end address in that segment.
 AX returns a BMP scalar, SI advances, CF=0. CF=1 only means no bytes remain.
 Bad/truncated/non-BMP sequences returnFFFDh and make bounded progress.
 A valid4byte scalar is consumed as a single unsupported glyph. CX,DX,DI and
 BX are preserved. The function does not treat NUL as an end marker: the
 caller decides that for NUL-terminated strings.

weber_utf8_encode:
 AX scalar, DS:DI destination with at least3free bytes. Writes1..3bytes,
 advancesDI, returnsCX byte count. It does not appendNUL. Surrogates become
 FFFDh. AX,BX,DX preserved. The caller must enforce destination capacity.

weber_unicode_width:
 AX scalar -> AX advance. PrintableASCII uses the host's real native width
 function; other BMP values use16/32 according to web_zoom. Controls become
 a native '?' advance. This function does not special-case LF/tab layout.

weber_unicode_open:
 Opens read-only D:\SWCJK16.FNT and validates its16byte versioned header.
 AX=0success,1failure. Safe to repeat; caches invalidated on a new open.
 It is also called lazily by the first font lookup. After failed open, the
 helper does not hammerDOS repeatedly for every character on the page.

weber_unicode_close:
 Closes the helper's file handle and resets the attempted-open flag. Call
 before returning to another foreground program/exit and on known card
 removal. After insertion, close+open explicitly retries and drops old cache.

weber_unicode_glyph:
 AX scalar -> DS:SI32byte native-oriented ink mask. AX,BX,CX,DX,DI preserved.
 SI may point to a cache entry or a local missing-glyph box; do not retain it
 across further lookups because the direct-mapped cache can overwrite it.
 Uses32-bit INT21h42h seek, bounded3Fh read. Missing files,glyphs,short reads
 and I/O errors return a visible locally-created outline box.
 A file I/O error closes the handle and suppresses repeated DOS attempts per
 glyph; explicitly close/open to retry after correcting the card or file.

weber_unicode_draw:
 AX non-ASCII scalar, BX portraitleft, CX portraity. Draws16/32pixel glyph
 through original NAV INT99h0Bh. Preserves general registers andES. Rejects
 rectangles escaping the200x640 panel. Caller must also clip to its content
 viewport so that a valid panel rectangle cannot overpaintNAV chrome.
 ASCII remains the original NAV13h path; this routine is not an ASCII font.

Original API evidence
---------------------
NAV load-image682C..688D receives0Bh and callsE14:CE (=E20E).
Request +4=long-axisY,+6=short-axisnativeX,+8=bitmapsegment,+0A=bitmapoffset,
+0C=mode. Header(dw bytesPerRow,dw rowCount,db0) is5bytes.
mode1 makes its cell white and XORs1bits as ink. Unlike native object03h,
repainting the glyph this way is idempotent, not an erase-by-XOR operation.
Normal portrait mapping is long=top, short=200-left-size.

Integration required before enabling
-----------------------------------
 - Keep raw HTML/document dataUTF-8, decode complete scalars for line widths,
   wrap and numeric entities; do not feed UTF-8 bytes to NAV's8bit text API.
 - Split each mixed row into ASCII runs (NAV13h) and local CJK glyphs (0Bh).
 - Reflow/paginate with18px small or34px large line spacing whenCJK is used.
   Normal content starts atportrait17,85; fullscreen0,37 in the compact UI.
   UI may change those coordinates; query current geometry, don't copy stale
   absolute positions into application assumptions.
 - Suppress original body text when this renderer is active, then paint after
   native background/controls. Don't paint the body overMENU/Forms/dialogs.
 - Respect viewport-bottom clipping, mixedASCII baseline, link hit areas,
   partial UTF-8 at8192byte input boundary and2048byte viewport boundary.
 - Run real guest at1x and real-card hot-removal/missing-font tests.
 - Chinese input is separate; PCE remains a Latin editor. No IME is included.

Verified tests
--------------
Actual assembled8086 code:414codepoint roundtrips plus malformed,overlong,
surrogate,truncated and non-BMP tests; all font range endpoints; seeks past
64KB; cache hits; close/reopen; absent,wrong,truncated assets; read failures;
16/32pixel scaling and screenbounds.

The unchanged original NAV E20E machine code was then executed independently
on the output glyph. Every pixel in the200x640 display was compared with the
official Unifont U+4E2D source glyph, including rotation and2x expansion.
Both comparisons passed. This does not substitute for a live guest display,
page layout or real hardware compatibility test.
