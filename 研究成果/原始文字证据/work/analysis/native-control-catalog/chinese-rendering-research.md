# 原始研究文字：chinese-rendering-research.txt

来源路径：`work/analysis/native-control-catalog/chinese-rendering-research.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

SimonWeber Chinese text: hardware-compatible implementation research
===================================================================
2026-10-10. Read-only research; no product source, ROM, card, or live chat
message was modified. This is an implementation proposal, not a claim that
Chinese browser input/display has already passed a real Simon test.

1. Recommended minimal architecture
----------------------------------
Keep Navigator's existing title, clock, Dock, dialogs, buttons, and ASCII
font service. Decode UTF-8 and wrap text on the Simon CPU. For each Chinese
glyph, read a 16x16 bitmap from the PC card and call Navigator's native
put-bitmap service. This is real local text layout from semantic HTML/text,
not a screen image of a remotely rendered webpage.

Use a compiled, fixed-width Unicode-indexed subset of an openly licensed
font. Do not load a desktop font engine, patch NAV's internal font pointers,
install a DOS TSR, or replace the original firmware's text renderer.

2. Proven original NAV API
--------------------------
Primary file: work/analysis/nav-unpack/nav.exe, MZ load-image offsets below.
The known MZ header is E00h bytes; add that only for raw-file offsets.

Existing text entry D6C9h:
 - D744..D76E selects numeric ROM font 1,2,3.
 - D7BC..D7CC increments the source offset by one and masks character with
   00FFh. D848..D856 multiplies that byte by two to index a glyph pointer.
 - This path is an 8-bit character renderer, not UTF-8 or DBCS.
 - No supported external-font registration API has yet been identified.
   This is not proof that none exists; no firmware-global mutation is needed.

Native put-bitmap: INT99h, AX=000Bh after the existing client registration.
Dispatcher 5E17h calls handler 682Ch..688Dh, which calls E14:00CE = E20Eh.
Request fields (byte offsets, hexadecimal):
 +04 long-axis/native X coordinate = portrait screen Y
 +06 short-axis/native Y coordinate
 +08 bitmap segment
 +0A bitmap offset
 +0C mode
Note that request pointer fields are segment THEN offset; a conventional
far pointer stored in an object is offset THEN segment.

Bitmap header consumed at E264/E268/E26C:
 dw bytesPerRow
 dw rowCount
 db bitmapMode             ; use zero as ordinary stock icon bitmaps do
 db pixelBytes[...]        ; starts at +5, not +6

Put-bitmap mode at E275..E2FF:
 0: XOR source bits over destination
 1: set destination area white, then XOR glyph ink mask (1 bit = ink)
 2: clear destination area, then XOR source bits (replacement source polarity)
Mode1 is convenient for a freshly prepared white text cell. This mode belongs
to bitmap service 0Bh; do NOT confuse it with rectangle-fill service05 modes.

The generic 34-byte object renderer also supports an external bitmap:
 object+1E/+20 = offset/segment, tested at 62F1..62FB, painted63D4..645E.
It reaches the same E20E routine. Its stored mode is XOR; use the direct0Bh
service for streaming glyphs rather than allocating one object per character.

3. Orientation and one independent execution check
-------------------------------------------------
The LCD's native mode is640x200, displayedROT90 as200x640. MAME's unchanged
driver documents the transform native(x,y)->portrait(199-y,x).
For a16x16 glyph at portrait(left,top):
 native long coordinate = top
 native short coordinate = 200-left-16
 header = dw2,dw16,db0
 Pretransform font data at build time:
 native_row[j].bit[k] = original_glyph[row=k,column=15-j]
where bit0 here means the leftmost/MSB-first bit within that row.
This avoids a transpose cost in the8086 drawing path.

Executed the original E20E16-bit machine code with Unicorn, not a mocked
drawing API:32byte bitmap with its first bit set, header2/16/0, coordinates
100/50, mode1, white VRAM. It returned normally at the far-return sentinel;
only VRAM offset07DCh changed FF->F7, exactly native(100,50).
This confirms bitmap header, coordinates, and mode1 polarity. Real NAV guest
integration, clipping, suspend/redraw and card-removal tests remain necessary.

4. Card and memory budgets (arithmetic, not measured final build size)
-------------------------------------------------------------------
Current weber_main.bin observed40613bytes; single-segment ceiling65536 means
the implementation must retain the existing safety margin/stack checks.

16x16 glyph =32bytes; do not embed all glyphs in the executable.
 - 6763 GB2312 Han glyphs:216416bytes, plus Unicode index and punctuation.
   About240KB is a useful small-font package, but missing traditional/rare
   characters are likely. Sorted sparse lookup adds an index.
 - U+4E00..U+9FFF,20992 direct-index slots:671744bytes.
   Direct lookup = (codepoint-4E00h)*32; no RAM character index needed.
 - Optional extensionA U+3400..4DBF:210944bytes.
 - U+3000..303F, FF00..FFEF, F900..FAFF,2000..206F:29696bytes.
   Combined ranges=912384bytes before the small range directory/license.
   This is within a1.8MB card even with the current browser and metadata.

Open the font file once, use DOS INT21h42h32-bit seeks and3Fh reads.
Suggested incremental RAM:64cached glyphs(64*(2+32)=2176bytes), a133byte
large-glyph scratch/header, <256bytes ASCII-run buffer, parser/layout state.
Code+cache about4..7KB is an estimate; actual assembly must be size-checked.
Do not expand the entire8192byte HTML input into a second UCS2 text copy.
Decode the bounded UTF-8 stream during layout/redraw; retain byte offsets at
complete character boundaries. Cache misses cost DOS I/O, so measure at1x.

Small Chinese text16px with18px line spacing gives12characters per200px line
and26rows in474px. Normal169px area fits10Han characters per line. A larger
zoom can be exact2x32px expanded locally into128bytes per glyph; then6Han
characters per200px line,34px line spacing. Both reuse the same card font.
Do not claim the existing ROM font1/3 line heights automatically fit CJK.
ASCII runs continue to use stock font13h; line height must accommodate the
tallest glyph. Update pagination and link hit boxes consistently.

5. Encoding / gateway division
------------------------------
Recommended wire text:UTF-8. The8086 validates/decode1..3byte BMP scalars,
keeps ASCII HTML syntax unchanged, and safely consumes unsupported4byte
scalars as one replacement character. Reject overlongs,surrogates,incomplete
sequences, and out-of-range values. Do not split multibyte characters when
truncating, paginating, editing or processing numeric HTML character entities.

If a site actually usesGBK/GB2312, the dial-up gateway may normalize its
declared/sniffed character encoding toUTF-8. This avoids a large legacy-code
mapping table on the card. This remains text transport, not screenshotting.
URL,form and response encoding rules must be kept separate: preserve raw URL
octets, percent-encode outgoing form bytes, and honor/track the original site
form encoding if reverse transcoding is required. Do not silently re-encode
compressed or binary responses. Current site behavior is owned by the other
research/integration task and was not established by this note.

6. Chinese input is a separate deliverable
----------------------------------------
The proven PCE route gives a stock Latin touch keyboard/editor, not a Chinese
IME. First milestone can read Chinese and send user-entered ASCII only, with
that limitation stated. Never label this as complete Chinese input support.

Hardware-compatible Chinese input path:
 1.PCE accepts one ASCII pinyin syllable (e.g.ni or lv) and returns throughNAV.
 2.Browser/companion card EXE loads an offline syllable->Unicode candidate list.
 3.NativeNAV buttons display candidate glyphs using external bitmap fields.
 4.User selects one; append itsUTF-8 bytes to a bounded composition buffer.
 5.Native controls provide next candidates/backspace/confirm/cancel. Only an
   explicit final user send action should submit an actual chat message.
This can be a small companion EXE to avoid pressure on the40KB browser segment.
Single-character pinyin is not phrase prediction or handwriting recognition.

Prefer generating a small candidate table directly from official Unicode
Unihan kMandarin data, retaining the Unicode license and version. A first
6763character subset is roughly14KB of character entries plus a few KB of
syllable index; polyphonic readings/ranking add space. Exact size and common
candidate ordering require a build/test. There is no verified built-in NAV
Chinese input method. An online IME adds privacy,latency and dependency costs
and is unnecessary for the minimum hardware-compatible implementation.

7. Font provenance / licenses / primary references
-------------------------------------------------
Recommended fixed source release:GNU Unifont16.0.04,normal(notJP) .hex.gz.
Official directory lists the compiled .hex and its signature:
 https://unifoundry.com/pub/unifont/unifont-16.0.04/font-builds/
 https://unifoundry.com/pub/unifont/unifont-16.0.04/font-builds/unifont-16.0.04.hex.gz
The .hex source format is codepoint plus8x16/16x16 hexadecimal bitmask; build
the named Chinese subset/native orientation on the development computer.
Do not install the5MBOTF on the Simon or distribute an unexplained HZK16 dump.

Official license:
 https://unifoundry.com/LICENSE.txt
 https://unifoundry.com/OFL-1.1.txt
It explicitly offers compiled fonts underSIL OFL1.1 as well asGPL2+ with the
font embedding exception. SelectOFL for the font asset, preserve attribution
and license with the font/card/source distribution, record transformation and
upstream hash/version, and give a subset/converted font its own name rather
than implying it is an unchanged officialUnifont build. Font assets remain
under their font license; a file format conversion does not erase the terms.
 https://openfontlicense.org/open-font-license-official-text/

Unicode pinyin data and permissions:
 https://www.unicode.org/reports/tr38/
 https://www.unicode.org/license.txt
OfficialUnihan supplies readings and mapping properties. Unicode LicenseV3
allows copying/modifying/distributing with its notice preserved. Pin a version.

An alternative pinyin-data repository advertisesMIT, but its README enumerates
Unihan,CC-CEDICT and other sources. Do not assume the top-level license alone
clears all incorporated dictionary material; direct officialUnihan is the
cleaner minimal starting point.
 https://github.com/mozillazg/pinyin-data
 https://raw.githubusercontent.com/mozillazg/pinyin-data/master/LICENSE

UTF-8 standard and validation requirements:
 https://www.rfc-editor.org/info/rfc3629/

8. Before claiming completion
----------------------------
Use local fixtureHTML first:Chinese-only,mixedASCII,entities,long lines,
unsupportedemoji,invalidUTF-8,card-font missing/removal. Check both layouts,
both zooms,Dock,help,clock,redraw,link navigation, and1x performance. Render
the same codepoints from the licensed source on a development reference and
compare individualglyph pixels after orientation; not a webpage screenshot.
Do not send messages to a live chat service as an unattended test.
