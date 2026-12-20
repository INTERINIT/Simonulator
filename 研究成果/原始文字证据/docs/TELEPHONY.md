# 原始研究文字：TELEPHONY.md

来源路径：`docs/TELEPHONY.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# Simon virtual AMPS telephony, voice and data

The MAME driver keeps the original hardware split:

- COM1/IRQ4 is the Mitsubishi three-wire RF deck used by `PHONE.EXE`.
- COM2/IRQ3 is the Cirrus CL-MD1224/MD1624 data/fax modem.
- Voice is an analogue bearer outside the V30 address space.

All three paths share the `-bitb socket.host:port` host link, but use separate
line prefixes and state machines.

## RF control

Guest-to-switch messages are `N`, `P ...`, `T XX`, `O number`, `A`, and `H`.
Switch-to-guest messages include profile `S`/`D`/`V`, incoming call `R`,
connected `C`, data bearer connected `C D`, busy `B`, hang-up `H`, and raw
injection `I XX`. `C D` keeps the RF leg active while COM2 handles the data.

The switch tracks each handset as Idle, Ringing, Connected, or BusyTone. An
originate request to a non-idle target produces `B` and does not alter the
existing call. Called-subscriber busy is not the same condition as cellular
traffic-channel congestion, so it must not open Simon's native "cellular
system is busy" dialog. The switch instead generates the North American
480+620 Hz cadence and sends it to the caller as `Y` downlink audio until END.

Phone POST returns `21h`. The diagnostic `24h` AUDIT transaction returns two
bytes, `24h` echo followed by healthy status `5Bh`. Returning only either byte
causes Simon's System Diagnostics to report a phone fault.

The `ADh`/`AEh` readiness audit also runs while the phone is idle. Both must
receive responses in that state: restricting the `AEh` acknowledgment to a
connected call causes PHONE.EXE to time out and repeatedly reset the deck,
blocking short touches. COM1 exposes each queued character to RBR/LSR/IIR
only after its serial character time, including when IER is changed.
COM1 also models TX busy and the THRE interrupt: BIOS can queue a dial-frame
trailer after initiating transmission, so an always-empty UART can strand it.

The production BIOS originates on the complete `18h + ASCII digits + 89h +
1Ah/1Bh` frame. `70h,11h..17h` selects earpiece volume 1 through 7; it is not
an addressed SEND/END key. Waiting for `70h,13h` (volume 3) delayed outgoing
calls until in-call audio initialization, and treating `70h,17h` as END
incorrectly hung up at maximum volume. The native release command is `88h`.

Numeric-page completion is reported with native `1Eh`, independent of the
handset call state. In Phone Pager, **Erase** selects deletion mode; selecting
a row and confirming sends `B1h..B9h`. The deck compacts its nine slots and
responds with `91h..99h`. Pager release updates the RF channel without
re-sending the registration profile.

### Remaining native UI timing limits

Reverse engineering and frame-by-frame emulator tests distinguish transport
latency from original application waits. PHONE's periodic AD audit contains a
fixed 500 ms delay. NAV also processes the A7 incoming latch in a synchronous
ring routine before returning to PHONE, which can postpone Answer redraw by
about 6.54 seconds. The same latch drives both the label and the ringer;
6Ah alone does not start the ringer. Earlier page/status notification can
change the UI phase and improve individual runs, but has not proved reliable
across call timing. These remaining short-touch/Answer delays are not claimed
as fixed, and no guest-memory or firmware UI patch is applied.

### Local regression coverage (2026-10-03)

The scripts under `work/analysis` use isolated ports/configuration directories
and stop their own processes. Native UI probes only observe guest memory and
operate the digitizer; they do not force call flags or GUI labels.

- `run_pager_erase_test.ps1`: three network pages, native middle/first/last
  Erase, compacted rows and an empty inbox after reopening; no handset call
  state during page delivery or release.
- `test_audio_transport.py`: mixed/fragmented PCM frames, real-time earpiece
  WAV recording; all 700 consecutive 10 ms windows contained audio.
- `run_rf_protocol_regression.py`: complete dial frames originate without
  a volume command; `70h,17h` does not hang up, volume 2 does not prevent the
  next originate, and `89h,1Ah` answers. These are UART-layer checks, not a
  claim that native side-key volume operation has passed UI testing.
- `run_duplex_phone_test.py`: real calls in both number directions retain
  Phone In Use, advancing timers and End. The stricter immediate-Answer and
  86 ms touch latency assertions still fail in some phases; diagnostic long
  presses are explicitly not counted as a successful responsiveness test.

## Voice bearer

Connected peers exchange `Y` packets of unsigned 8-bit PCM at 8 kHz. The
driver batches uplink into 160-sample/20 ms frames and accepts both those
and the original 16-sample frames. Downlink starts after a 60 ms jitter buffer
and renders through `voice_dac`. A WAV image
mounted as `-voicein file.wav` is sampled as the local microphone. Mute gates
only transmitted audio. Network-generated call-progress audio (currently the
called-subscriber busy cadence) uses exactly the same downlink path.

This is intentionally deterministic and suitable for regression recordings.
Live host microphone capture is not yet implemented.

TCP is drained independently at 100 Hz with bounded fixed-size `read_some`
calls. Using the image `fread` fill-buffer helper on this duplex socket can
pre-fetch bytes into a file cache that a subsequent write invalidates. Frame
writes are batched, and the switch retains unsent tails under backpressure.
Switch sockets are processed fairly and generated audio uses absolute 20 ms
deadlines so processing time does not reduce the sample rate.

## Data modem bearer

COM2 also implements the diagnostic-facing Cirrus command behaviour used by
Simon: `ATV0` selects numeric result codes terminated by a single carriage
return, and `ATI4` reports decimal `24` (bits 3 and 4 set) for the two fitted
16 KiB SRAM banks. This is sufficient for **Run Diagnostics > Test System** to
leave its modem phase and proceed to the interactive memory/display tests.
`ATI0..ATI7` and the basic Class 0/Class 1 `+FCLASS` query/set forms are also
present. **Test Phone** separately passes through the COM1 RF-deck AUDIT path.

The COM2 Hayes parser sends these messages:

- `M D number`: dial a data service.
- `M X hex`: online binary data.
- `M H`: hang up.

The switch returns `M C 2400`, `M B`, `M N`, `M H`, or `M X hex`. The guest
therefore sees standard `CONNECT 2400`, `BUSY`, and `NO CARRIER` result codes.
Online data is binary transparent; `+++` returns the driver to command mode.

Default local service numbers:

- 5551000 — transparent echo.
- 5551001 — ONEW Mail Gateway prompt/test service.
- 5551002 — fax bearer sink/acknowledgement service.

Override them with `-DataServiceNumber`, `-MailServiceNumber`, and
`-FaxServiceNumber` on `cellular_broker.ps1`.

The echo path is covered by an end-to-end UART regression that verifies
`ATDT5551000`, `CONNECT 2400`, and byte-for-byte return data. The mail and fax
endpoints currently provide deterministic carrier/service test layers only.
They do not yet constitute an interoperable cc:Mail NFT server or a complete
T.30 fax peer; those application protocols remain future reverse-engineering
work based on captures from original services and equipment.
