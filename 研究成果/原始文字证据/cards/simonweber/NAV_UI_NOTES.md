# 原始研究文字：NAV_UI_NOTES.md

来源路径：`cards/simonweber/NAV_UI_NOTES.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# SimonWeber native Navigator UI

The browser uses the resident `INT 99h` API, the same 34-byte object records
and native fonts, frame drawing, title clock and Dock as the production Simon
applications. It contains no LCD framebuffer renderer. CPU target is 8086/V30.

`weber_ui.inc` goes last in the same segment as the main executable. The main
program provides `weber_url` (256 bytes), `weber_page` (2048 bytes),
`weber_status_text` (64 bytes) and `weber_form_label` (64 bytes), initializes
DS=CS and DF=0, and calls `weber_ui_init`. The include reserves 2048 bytes after
the table for Navigator scratch; don't put persistent data there.

Near-call interface:

- `weber_ui_dispatch`: blocks in native dispatch, returns AX event ID.
- `weber_ui_redraw`: redraws the entire native page after buffers change.
- `weber_ui_message`: BX selects a native message stem, e.g. `d:webhelp`.
- `weber_ui_launch`: BX is an EXE command for native service 22h.
- `weber_ui_edit_url`: launches the stock text editor described below.
- `weber_ui_set_view`: AX=0 normal, AX=1 fullscreen; adjusts native records,
  without drawing. Fullscreen hides title, clock and Dock.
- `weber_ui_set_menu`: AX=0 page, AX=1 browser menu, AX=2 Web Form,
  without drawing. The caller owns the navigation stack.
- `weber_ui_set_zoom` / `weber_ui_get_zoom`: AX=0 or 1, selecting actual ROM
  fonts 1 and 3. The caller reformats the source document and redraws.
- `weber_ui_metrics`: AX=fallback columns (normal14/8, fullscreen16/10),
  BX=page lines (normal30/16,
  fullscreen37/20). Actual wrapping should use `weber_ui_pixel_metrics`:
  AX=169 pixels normally or200 fullscreen, DS:BX points to95 printable-ASCII
  glyph advances. `weber_ui_line_pixels` returns the same pixel width.
- `weber_ui_set_progress`: AX=0..100 actual transfer progress; immediately
  redraws only the native bar's interior, not the whole page.
- `weber_ui_set_links`: AX=current viewport byte offset in `document_text`,
  CX=0..8 links, DS:SI=start-word array, DS:DI=end-word array. Copies the
  half-open ranges; call after each new viewport is produced.
- `weber_ui_set_forms`: DS:SI=four field start words, DS:DI=four end words,
  AX=submit start, BX=submit end. Empty ranges are inactive. Metadata is
  copied; the main program must clear/update it when the document changes.
- `weber_ui_link_index`: AX=80h..9Fh event -> AX=item index, DX=kind
  (0 link,1 field,2 submit), CF=0. Invalid or menu-hidden hits return CF=1.

Event IDs: Refresh=64h, URL=65h, Next=66h, Prev=67h, Links=68h, Connect=69h,
Full=6Bh, MENU=6Fh, Large Text=70h. Full and Large Text are native buttons;
the caller toggles their application state. In the browser menu,70h means
Forms instead. The menu contains URL, Links, Connect and Forms; it has no
separate Back item. Web Form uses65h for Field,68h for Edit and69h for
Submit (GET), hiding6Fh/70h. Its first button reads the caller's dynamic
`weber_form_label`, for example `account\n(empty)` or `password\n********`.
The original Dock supplies Help, Phone, Office and Back, even when entered from Full.
The original Dock returns Help=0Ah, Phone=0Bh, Office=0Ch, Back=0Dh.

`WEBERMSG.@US` record 1 contains `51\r\n` followed by fifty-one `-1\r\n`
lines. The original first19 records are unchanged in order;32 application-owned
invisible hit records follow them, with IDs80h..9Fh. Every label is a local
text pointer; body and address are caller buffers.
The record uses the same offset-table resource container as SMTS.
Body text uses LF line breaks: CR is a printable glyph in this low-level native
text renderer. Wrap to the returned pixel width and line count. Pagination is
owned by the browser. Unbounded text can overpaint the
navigation row because this particular primitive does not clip to the object.

## Native URL editor

The production SELECT application invokes the ROM `PCE.EXE` editor for Calendar
and To Do. SimonWeber uses the same documented-by-disassembly command form:

```text
C:\PCE.EXE D:\WEBURL.TXT Web_address /M240
```

Write the URL to the card before switching. PCE changes underscores in the title
token to spaces and `/M240` sets its text-line parameter. This is not a proven
hard limit on all editor input: the browser must bound and validate the URL
when reading the file. Its original Simon predictive/touch
keyboard performs editing. Pressing its native Done Dock button saves the file,
calls NAV service 24h and returns to the parent application. Navigator restarts
the browser, so it must reload the URL and any other persisted browser state.

This route was tested with the unmodified ROM: URL button -> native keyboard ->
Done -> browser. It uses the real firmware editor, not a reimplementation or
modification of the original program. PCE also supports `/B` for a view-only
path, `/H` for a help resource, `/I` for help record and `/N` for notes mode;
SimonWeber needs none of those flags for URL editing.

Empty form values must be handed to PCE as a CR/LF text line, not a zero-byte
file. With zero bytes, the original editor creates only its protected heading
and separator nodes; no editable body node exists and all character keys give
the rejection beep. Writing CR/LF creates an editable empty line without
patching PCE. Form restore strips the terminator, so pressing Done without
typing still returns an empty value. The original nonempty handoff is unchanged.
`test_form_editor.py` executes these actual 8086 paths with a simulated DOS
filesystem, including bounded reads, temporary-file cleanup and short writes.

## Background and control findings

The terminator's far pointer selects 40 bytes of *background strips* (the
original applications commonly store them just before the object table):
40 rows of 16 pixels, covering the 640-pixel panel. `NAV.EXE` load-image offsets
602Ah..60C7h load the ROM's strip bitmap by ID and repeat it at each row marked
with that ID. Earlier SMTS notes called this opaque page state. The browser
extends the original white content panel with ROM strip 02h and preserves the
original title and Dock strips.

The current controls reproduce Phone Send: flags0028h, hit area54x39,
font2, text offsets+4/-5, ROM ICN002Ch at offsets-5/-6. **This XOR bitmap
must be composed over the original BGI25h strip.** BGI02h under the same
bitmap produced the earlier erroneous stipple inside the buttons. Correcting
the original background composition fixes the appearance without custom
bitmaps or firmware patches. Controls remain aligned on Phone's 48-pixel row
spacing, including the bitmap's texture phase.

Original Phone Power changes flags0028h to0022h when selected, keeping ICN2Ch
unchanged. Full uses this same selected border. This was verified OFF/ON/OFF
against original Phone record0070h at6EBE8h, not inferred from a bitmap name.
Proof: `work/analysis/native-control-catalog/phone-power-proof/`.

The progress bar follows FILER's original implementation, not a changing
outline masquerading as a fill. Its border is a flags0002h thin native rectangle.
Original FILER code6C220h..6C266h clears the interior with INT99 AX05h,
mode2, then draws used space with the same service, mode4 (XOR). SimonWeber
does exactly this on every update, using received-byte percentage instead of
disk-used percentage. Request words+4/+6/+8/+0A/+0C are long-axis top,
reversed short-axis right edge, height, inclusive horizontal span, mode.
The entire interior is cleared before drawing a new fill; zero skips the
second call. The compact status layout places the URL above the bar: normal
URL/bar atY50/65, fullscreen atY2/17. Font1's13-pixel address line has a
two-pixel gap before the bar. Fill interiors start atY68/20 respectively.

The selected MENU appearance reproduces the actual original Phone Menu, not
the Phone dial-pad key grid. Evidence is the live table at6FFAEh with its
terminator background pointer6D3Ch:2BC6h. Four ICN11h paper-tab items retain
the original158x39 geometry atY74,127,180,233, font2 and+4/-5 text offsets.
URL now uses the original wide rounded-rectangle ICN0Ah in the first row,
instead of the folder/tab ICN11h. This fixed-size ROM shape is not a stretched
Phone Send button. Web Form's dynamic Field uses the same rounded shape.
The outer folder is the original BGI00/02/03 strip composition. This page
always restores the standard title, clock and Dock, and hides page progress
and body text. Closing it restores the prior fullscreen/zoom state.

Large Text now replaces the experimental slider with an A1-style native
button (ID70h), carrying the two-line label `Large\nText`. Its flags toggle
0028h/0022h, exactly like the other selected native key. Fullscreen places
Prev/Next/MENU atY541 and Refresh/Large Text/Full atY589, leaving the body
Y34..524 for37 small-font or20 large-font lines. Normal layout provides30/16
lines from bodyY82 and hides Large Text with flags0. All live input uses native AX0Ch;
there is no slider dispatch path in the browser. The prior Sound Settings
slider research file remains as evidence but is not included in the build.

Shape0060h means no extra fixed bitmap. Fixed bitmap sizes cannot be resized
by changing hit geometry. Objects belong to the table installed with service
29h; service12h only looks up their indexes, not registration or activation.

Native text layout services 14h/17h/19h were also located in NAV, but the browser
does not rely on the still-unverified linked-node editor state structure.
Service 11h is a low-level input dispatcher, not a proven nonblocking yield.
Do not use either as a network-wait shortcut without further verification.

## Evidence

Pen-only test sources and generated screenshots are under
`work/analysis/simonweber-ui/`. They use a separate 1.8 MB diagnostic card.
`frame-5450.png` shows the browser with title/time, URL, Go/Connect, three page
buttons and original Dock. `frame-7400.png` shows the original PCE keyboard.
`frame-10000.png` shows the browser restored by native Done.

The initial test also activated all five non-editor controls. Observed native
event IDs in order were 0064h, 0067h, 0066h, 0068h and 0069h; `events.txt` records
them. This confirms that Go returns event 0064h, and the small
native rectangle controls retain normal activation semantics.

Original PCE research source came from the verified SMTS Copy Disk C result:
SHA-256 `25c682d2580e9dede1d0a885f361b0c13bb5842aff67153246adc46ca4b3936e`.
The older `work/analysis/simon-system/pce.exe` has a different hash and fails
DIET's CRC check; do not use its disassembly as evidence.

## Corrected low-level API findings

The following offsets are offsets in the decompressed `NAV.EXE` load image,
not universal runtime addresses. They were checked against the code, rather
than inferred from successful UI operations.

- **02h** redraws the entire current object table and background strip image.
  Dispatcher 5D9Eh calls renderer 5FFDh with selector 7D00h.
- **03h** redraws one object selected by ID in request word +4. Dispatcher
  5D75h calls 5FE7h, which forwards to the same renderer. The original Button
  Test uses this after changing its checkbox bitmap ID.
- **12h** takes an object ID in request word +4 and replaces it with its
  zero-based table index, or FFFFh when absent. Handler 6A3Fh..6A63h calls
  lookup 7D6Fh..7DACh. The lookup advances by 34 bytes and stops at an object
  whose height word +8 is zero. This is **not** registration, focus, or
  enable/disable. The prototype's lookup loop discards the returned indexes.
- **13h** is a low-level original text drawing service, not a button-state
  setter. Handler B52Eh..B590h takes a far pointer from request +4/+6 and
  forwards nine words of that parameter record to the original font renderer
  at D6C9h. The first word of the request far pointer is the segment and the
  second is the offset in this wrapper. It is not used by the browser.

Fullscreen reading hides an object by clearing its payload/hit flags and giving it
a nonzero one-pixel geometry. Height must not be zero because it terminates
12h's lookup scan. The clock's special7FFEh ID becomes7FFDh while hidden,
so NAV's periodic search does not rediscover it and paint the clock back over
the page. Returning to normal restores the original records. These changes
affect application-owned records only, not resident NAV or ROM data. MENU is
a separate native page and deliberately restores chrome; closing MENU hides
it again when the saved reading mode is Full.

For a reproducible comparison of real Navigator button primitives and held
states, see `work/analysis/simonweber-ui/NATIVE_CONTROL_CATALOG.md`. In
particular, visible texture in bitmap2Ch/35h did not mean disabled: it was the
incorrect background composition described above.

## Selected-layout regression evidence

`work/analysis/simonweber-ui/selected_ui-195254/` is an isolated 1.8MB test
card, not the release card. `progress-0.png`..`progress-6.png` show repeated
0,25,60,100,25,0,100 percent fills. A scan line through the154-pixel interior
contains0,37,91,153,37,0,153 dark pixels in the captured image; the one-pixel
sampling offset explains the count versus full154-pixel span. There are no
accumulated XOR remnants or page-wide stripes. The same run exercises MENU,
Back, Full, slider endpoints, and return to normal. `frame-13500.png` remains
fullscreen after more than70 simulated seconds without title/Dock reappearing;
`frame-14300.png` restores the advancing title clock and native Dock.

This UI-only probe deliberately supplies fixed text and therefore does not
test large-font word wrapping; the browser's HTML formatter is responsible
for reflow using the metrics above. Real transport/browser tests are separate.

The final browser integration was exercised in
`work/analysis/simonweber-e2e-195623/`: real AMPS dial, UART HTTP reception,
byte-driven progress, both fonts, MENU, and fullscreen idle/restore. After the
stock backlight times out, the test first wakes the screen with a blank-paper
touch and then presses Full; the first wake-up touch is intentionally consumed
by NAV. `restored-after-minute.lcd.png` shows the live title clock and Dock back
in normal mode. `simonweber-e2e-195539/` also verifies route selection across
AMPS -> RJ11 -> AMPS accessory changes between completed transfers.

`work/analysis/weber-editor-20261010-195657-10276/` verifies MENU -> URL ->
the real PCE keyboard -> Done -> an interactive browser. The test additionally
reads the FAT12 file and confirms the unedited URL survives the round trip.

Historical slider probe `selected_ui-195542/drag-events.txt` verifies real guest pen
dragging, rather than just clicking an endpoint. While the pen remains down
and crosses180→140→90→32, the native thumb moves but release-event count
stays0. Releasing produces exactly one70h event; dragging back and releasing
produces the second. Screenshots `drag-7370.png` / `drag-7480.png` show the
thumb moving before the application changes font on release. Neither this
test nor the implementation writes simulated touch events into guest RAM.

## Current Phone Menu / Large Text verification

`work/analysis/simonweber-ui/paper_menu-201012/` tested the earlier layout with
numbered lines, rather than the older fixed-text slider probe. Frame5500 shows
all29 normal small-font lines; frame7050 shows all36 fullscreen small-font
lines; frame7550 shows all19 fullscreen large-font lines. The final line in
each case remains above the button artwork, without masking or truncation.
Frame7308 captures native held-state inversion of Large Text, and7550 its
selected border after release. Frame8050 restores the original title, clock,
folder-style menu and Dock while retaining the logical Full/large-text state;
8550 returns to that fullscreen state. Frame9250 toggles back to small text.
Frame13500 remains fullscreen after more than70 simulated seconds, and14300
restores the normal page and native Dock. Standard release-card contents were
not used or overwritten by this probe.

## Closed normal panel and borderless full-width reading

The ROM background resource is actually `.bgd` (older research called it
BGI). Normal reading repeats ID02, which supplies the two side edges but no
horizontal closing edge. `web_reading_border` adds only the two missing
horizontal segments with native INT99 AX06h atY48 and479, reversed short
axis189..10. The original side pixels at portraitX9 and190/191 are not XORed
again, so the corners remain connected. MENU's original folder is unchanged.

Fullscreen intentionally has **no reading border**. The first33 strips use
original `.bgd` ID24, the completely white200x16 ROM tile. Its five-byte
header is `02 00 C8 00 00`, followed by400 `FF` pixel bytes and the original
terminator. Body short-axis coordinate199, width200 and text offset0 put the
text's origin at portraitX0, with no UI-added side padding. Glyphs may retain
their intrinsic blank columns. Both native font levels wrap to200 pixels;
normal169-pixel wrapping remains unchanged. The later compact status layout
described below increases the vertical capacity without changing these widths.

`paper_menu-201431/` checks these final boundaries. Both normal horizontal
segments are continuously dark through portraitX9..191. The fullscreen first
and last small-font lines contain16W+M (16x12+8=200 pixels); the rightmost
M column atX199 contains8 dark pixels, matching ROM column1FE0 exactly.
Large-font lines contain10W (10x20=200 pixels); the last three columns contain
6/3/0 dark pixels, also matching the ROM glyph including its blank column.
Thus the letters are not truncated to create the edge alignment. Lines36
and19 remain fully above the button area.

Final browser end-to-end evidence: `simonweber-e2e-201630/` verifies a real
AMPS HTTP load, both Large Text states and their native border flags, MENU
entered from Full, return via the Dock arrow, ordinary MENU's paper Back item,
and restoration after the backlight timeout. Automated pixel checks require
edge-to-edge blank paper in Full and continuous top/bottom rules in normal
view. `simonweber-e2e-201645/` follows a link through the paper menu and loads
the second page. `weber-editor-20261010-201201-24184/` separately checks the
paper URL item -> native PCE -> Done round trip without changing the address.

## Compact address-above-progress layout

`work/analysis/simonweber-ui/paper_menu-203137/` verifies the compact status
layout using only native controls, a separate diagnostic card, and pen input.
Frame5750 shows all30 normal small-font lines;9050 shows all16 normal
large-font lines. Fullscreen frames7050 and7550 show37 small-font and20
large-font lines, with the same exact200-pixel test strings at both the first
and last rows. The last native glyph extents areY474/468 in normal mode and
Y517/516 in Full, safely above the normal panel'sY479 closing rule or the
Full button artwork beginningY535. There is no clipping or button overlap.

The native body text offset is+3 on the long axis: bodyY82/34 therefore
places the first glyph atY85/37. Line advances remain the actual ROM font
heights13/24. The body heights398/490 do not themselves clip text; callers
must continue to respect the returned30/16 and37/20 row counts. MENU,
selected Large Text/Full borders, the six-key fullscreen layout, and the
borderless200-pixel reading width are unchanged. Frames13500/14300 cover
fullscreen idle and restoration of the original title clock/Dock. The standard
card was not read or overwritten by this probe.

A separate visual issue was noticed while checking MENU: normal-to-MENU can
erase the title and three Dock icons while leaving their records intact. This
also occurs in the older `paper_menu-201431/frame-6050.png`, so is not caused
by the compact layout. Repeat probe `paper_menu-203521` captures unchanged
chrome records in passive memory dumps6050/8050, while Full-to-MENU8050
shows the full chrome correctly. This remains an independent redraw issue,
not a verified change to MENU in this compact-layout patch.

## Web Form menu and rounded URL control

`paper_menu-204454/` verifies the added form page and the latest menu request.
Frames5878/5900 show the URL button held/released;6178/6350 show the dynamic
two-line Field held/released. Both use original ICN0Ah, flags0028h,158x39
hit geometry and bitmap offsets-4/-5. They have clear white interiors in the
original paper background and native black/white press feedback. No copied
bitmap, background patch, scaling, or special input implementation is used.

The browser menu reuses the hidden Large Text object for Forms70h. A separate
form page reuses65h/68h/69h for Field/Edit/Submit (GET), changing only native
records and local string pointers. All Back menu items are hidden; the probe
uses Dock0Dh to return Form -> Menu -> reading. The object count remains19.
There is no browser/form-state persistence in this UI include: it is the
main program's responsibility, as are PCE editing and actual GET submission.

The previously recorded intermittent MENU title/Dock repaint issue remains
unresolved in this UI-only work. A trial preclear and a diagnostic delay were
not retained in product code; neither should be treated as a verified fix.

## Inline webpage links and form fields

`weber_link_ui.inc` uses only native object records and NAV graphics services.
Each redraw scans the current ASCII `weber_page` using the exact active ROM
font advances. A link spanning multiple lines receives one hit rectangle per
visible line fragment; they map back to the same link index. Byte positions
include LF and are relative to the caller-supplied viewport/document offset.
Field ranges take priority over anchor ranges. At most32 visible regions are
installed; later fragments are not represented once this bound is reached.

Link records use flags0020h, no text pointer, and ICN60h (no bitmap). The
native dispatcher provides the pressed-state inversion and event delivery;
the body object's noninteractive0008h flag does not consume those events.
Underlines occupy the last pixel of the native13/24-pixel line cell. They
use NAV AX05h, mode1 (AND-clear to black), rather than XOR, so a descender
already touching that row is not erased. Pagination height is unchanged.

Inline fields and the submit placeholder use flags0022h, Navigator's own
thin rectangle plus native hit behavior. Their frame is one pixel inside
the body width and extends three pixels above/below the glyph cell. The
formatter must give each placeholder its own line, a blank line before and
after, and leading space to avoid the frame touching its text in Full mode.
Field text/value/password masking and actual editing/submission belong to
the main program, not this UI layer. MENU and Web Form hide every inline hit.

`web_hit_objects` points to the32 extra records; `web_hit_count` is a word.
`web_hit_kind` and `web_hit_index` are32-byte arrays for read-only test
inspection. The original first19 record offsets remain stable. These arrays
and all other persistent metadata remain before the terminator/scratch area.

`work/analysis/simonweber-ui/test_hit_regions.py` executes real assembled
8086 instructions under Unicorn and verifies split-link widths, viewport
offsets, both layouts/fonts, fields, submit, event resolution, hidden menu
records and the32-region bound. `hit_probe-205914/` then verifies the same
controls in the unmodified NAV runtime using only emulated pen input:
events80h,81h,82h,83h resolve to link0,field0,field1,submit0. Full/large link
and field taps also resolve correctly; MENU reports zero active hits and
Dock return rebuilds them. Frames5175/5210 show normal underlines and native
press feedback;7050 shows Full with large text;8050 shows the separate menu.
The probe neither writes firmware memory nor overwrites the standard card.

## Empty native-editor inputs: real keyboard regression

The inline hit regions and the privacy-help Back action do reach stock PCE.
However, a zero-byte input file is not equivalent to an editable empty line:
PCE creates only its protected title/separator nodes, so keyboard taps are
rejected. `/M96` is the text-line limit, not a request for a 96-byte edit buffer.
The application handoff now writes CR/LF for an empty field; restoration strips
that line ending, so leaving the editor untouched still represents an empty
value. This is a DOS-file handoff correction, not a ROM or UI-control patch.

`test_empty_form_guest.py` and `.lua` use a local fake-account page and only
real pen input. The runner derives the project directory from its own path,
uses an isolated card and switch (default port5678), saves screenshots only,
and fails unless MAME exits normally and the result starts with `PASS`.
Historical probe `work/analysis/simonweber-ui/empty-form-211546/` reproduces the
rejection: the keyboard is visible, tapping `a` does not insert text, and Done
returns an empty field. Candidate `empty-form-211734/` verifies the CR/LF fix:
normal empty account -> `a`; Full empty password -> masked value after Done;
Full repeated account editing -> `aa`. The normal/Full reading state is also
preserved. Historical screenshots and read-only memory dumps contain only
fake fixture data; the routine regression no longer dumps guest memory.
No standard card or firmware memory is changed by this regression.

## Progress-frame height and transient refresh stripes

The original NAV rectangle routine at CD3Eh does not accept every small
height at every alignment. Its middle-word count is computed as signed
`(height - (16 - (top & 7))) >> 4`, without clamping a negative result. Our
compact progress frame was at top65 in normal mode or17 in Full; both have
remainder1. Height14 therefore produced `FFFFh` instead of a bounded count,
causing a long XOR loop through display memory. Height16 is safe for either
position; the lower edges80/32 still precede body origins82/34. Only the frame
height changed. The original Filer-style fill coordinates/modes are unchanged.

The old49988-byte payload was reproduced using `test_post_form_guest.py
--refresh-only --refresh-count 2 --payload weber_main.bin` and an explicit
candidate `--switch` on private port5682. In
`work/analysis/weber-post-form-20261010-231300-24924/`, frames8685..8700 and
8710..8725 show the same alternating vertical columns as the user's screenshot.
The sampled central region contained2400 zero bytes in one CGA bank and2400
FF bytes in the other. Mode03h, mode-B00h and CRTC start0000h did not change;
the problem is not a host screenshot effect or a graphics/text-mode switch.
Finished-page screenshots alone missed this transient.

The optional refresh monitor records bank statistics every five frames and
captures at most20 contrast/ending frames, with only the16KiB display banks
and a small native graphics-state report. It never dumps all guest memory.
`--refresh-full --refresh-count 4 --assert-no-stripes` covers two normal and
two Full loads and fails on an opposing-bank contrast. The ordinary POST
regression remains local-only and still checks that Refresh does not repost.
