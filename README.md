# Simon AMPS Laboratory Switch

`Simon_AMPS_Switch.exe` is the native Windows cellular switch used by the
Simon MAME driver.  It replaces the original PowerShell prototype while
remaining wire-compatible with it.

## Build

Run `build_switch.ps1` from PowerShell.  The repository-bundled MSYS2 UCRT64
GCC is used, so no Visual Studio installation is required.

The release build is statically linked with the GCC, C++ and pthread runtime
libraries.  It therefore does not require `libgcc_s_seh-1.dll`,
`libstdc++-6.dll` or `libwinpthread-1.dll` beside the executable.  Launch the
switch through `D:\MAMESIMON\Start_Switch.bat`; the script uses the executable
from this directory explicitly so an older copy on `PATH` cannot be selected.

## Network model

- Registration and profile delivery occur on control channel 334.
- A mobile-originated call is logged as RECC origination, FOCC page, page
  response, forward-voice-channel assignment, SAT acquisition and alert.
- Voice channels are allocated from 354 through 666.  The assigned SAT is
  5970, 6000 or 6030 Hz.  SAT and 10 kHz ST are RF-deck supervisory state;
  speech and DTMF are carried as real 8 kHz unsigned PCM.
- Busy and ringback are network audio, not handset-generated status messages.
- Connected mobiles return SAT every 250 ms; a five-second loss releases the
  voice channel.
- Call and pager release restore channel 334 without re-sending registration
  or operator information. The mobile remains registered throughout.
- PCM generation uses an absolute 8 kHz sample clock. Socket reads are bounded
  and round-robin, and queued writes retain partial packets under backpressure.
  Call-control latency is independent of the mobile's assigned number.

## Regression checks

`powershell -ExecutionPolicy Bypass -File test_switch.ps1 -TestPort 5655`
checks calls, in-band DTMF, paging and the mail relay, writing its log under
`test-output/5655`. `python test_transport.py --port 5667` checks both call
directions under sustained socket load, the PCM sample rate, absence of
registration packets after release, and lossless delivery through a restricted
TCP receive window. The latter uses a temporary log directory and cleans up
its own switch process. Both tests use synthetic handsets; they do not verify
the Simon guest UI or replace emulator integration tests.

## Service numbers

- `5551000`: 2400 bit/s echo service
- `5551001`: Simon Mail gateway
- `5551003`: SimonWeber web gateway
- `5552000`: self-service numeric pager

To send a page by phone, dial `5552000`. Press `1` for English or `2` for
Mandarin, then enter the recipient's four-digit mobile number and press `#`.
Enter 1 to 32 message digits and press `#` again. Press `*` to start over.
The service confirms when it has queued the request.

In SimonWeber, open `http://simon.local/` and choose **Send a numeric page**.
Enter the recipient's mobile number and the message digits. The page reports
whether the switch queued the request or the recipient is unavailable.

The switch GUI can originate a numeric page without using a Simon as the
sender.  Enter the recipient's mobile number in **Page to**, enter the numeric
callback/message in **Digits**, then press **Send network page**.  The switch
performs the AMPS page and voice-channel assignment, lets Simon's RF deck
silently auto-answer, and sends `#digits#` as real in-band DTMF.  The signalling
audio terminates in the deck and is not played through the earpiece.  Simon
stores the digits in the native nine-entry Phone Pager list and sounds a short
alert only after the complete page is received.  The recipient must have **Accept Pages**
enabled in Phone Settings.

To set up the original Simon Mail app, register a mailbox through the switch's
mailbox manager or **Register a Simon Mail mailbox** at `http://simon.local/`.
In Simon Mail settings, enter the mailbox name and password you registered.
Set both **Post Office Name** and **Post Office Phone Number** to `5551001`.
Address new mail to the recipient's registered mailbox name and tap
**Send and Receive** to exchange messages with the post office.
