"""Build the 1.8 MB SimonWeber software card using Simon's CardTrick layout."""
from pathlib import Path
import argparse
import importlib.util

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("smts_card_format", HERE.parent / "smts/make_smts_card.py")
card = importlib.util.module_from_spec(spec)
spec.loader.exec_module(card)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--payload", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--files", type=Path, required=True)
    parser.add_argument("--url", default="http://simon.local/")
    parser.add_argument("--number", default="5551003")
    parser.add_argument("--mode", choices=("auto", "amps", "rj11"), default="auto")
    args = parser.parse_args()
    if len(args.url) > 239 or not args.url.startswith(("http://", "https://")):
        raise ValueError("URL must be ASCII HTTP(S) and under 240 bytes")
    if not args.number.isdecimal() or len(args.number) > 30:
        raise ValueError("Number must contain 1 to 30 digits")
    files = [
        ("CARDTOOL.EXE", card.add_mz_header(args.payload.read_bytes())),
        ("WEBURL.TXT", args.url.encode("ascii") + b"\r\n"),
        ("WEBNUM.TXT", args.number.encode("ascii") + b"\r\n"),
        ("WEBMODE.TXT", {"amps": b"0", "rj11": b"1", "auto": b"2"}[args.mode]),
        ("WEBERMSG.@US", card.build_message_resource([
            # 19 chrome objects + 32 native link/form hit regions. All strings
            # live in the guest segment; no message entry may replace them.
            # A resource entry must not overwrite the body/URL/status pointer.
            b"51\r\n" + b"-1\r\n" * 51
        ])),
    ]
    # NAV filenames are DOS 8.3: stem + MSG must fit eight characters.
    messages = {
        "WEBHEMSG.@US": "SimonWeber 0.2\r\nRefresh: dial, load, hang up.\r\nNext / Prev: page text.\r\nURL: native editor; Done visits automatically.\r\nLinks: select; Refresh: open.\r\nForms: select field, Edit, then Submit.\r\nEditing never submits a form.\r\nFull: hide or restore title and Dock.\r\nLarge Text: toggle native font size.\r\nBold border means enabled.\r\nUse Dock Back to leave menus.\r\nAddress above the byte progress bar.\r\nConnect: Auto / AMPS / RJ11.\r\nHTTP(S) uses a gateway.\r\nNo JavaScript, Chinese fonts or images.\r\n",
        "WEBATMSG.@US": "Automatic line selection.\r\nAt each Refresh, Simon BIOS reads the accessory identification pins.\r\nRJ11 adapter: use the internal modem over a telephone line.\r\nOtherwise: use AMPS cellular dialing.\r\n",
        "WEBAMMSG.@US": "AMPS cellular mode selected.\r\nRefresh uses Simon BIOS phone dialing, then the internal data modem.\r\nGateway number: WEBNUM.TXT on card.\r\nDefault virtual number: 5551003.\r\n",
        "WEBWIMSG.@US": "RJ11 landline mode selected.\r\nConnect the Simon modem adapter to a telephone line.\r\nRefresh uses the internal modem ATDT command.\r\nSet your real server number in WEBNUM.TXT.\r\nPhysical hardware is not yet tested.\r\n",
        "WEBDIMSG.@US": "Could not save the editing data.\r\nCheck that the PC Card is inserted, writable, and has free space.\r\n",
        "WEBFOMSG.@US": "The stock editor does not mask passwords.\r\nTemporary files on this card contain clear text while editing.\r\nThey are deleted on return, not securely erased.\r\nUse a test account and protect the card.\r\nEdit never sends data. Only Submit or Send sends this form.\r\nPrefer HTTPS for passwords.\r\n",
        "WEBNFMSG.@US": "No supported form on this page.\r\nSupported: first GET or urlencoded POST form, up to four text/password/hidden fields.\r\nFile upload and JavaScript forms are not supported.\r\n",
    }
    files.extend((name, card.build_message_resource([("1\r\n"+message).encode("ascii")])) for name, message in messages.items())
    args.files.mkdir(parents=True, exist_ok=True)
    for name, data in files:
        card.dos_name(name)
        (args.files / name).write_bytes(data)
    card.build_fat12(args.output, files, 0x1c0000)
    print(f"Built {args.output}: {args.output.stat().st_size} bytes; client {len(files[0][1])} bytes")


if __name__ == "__main__":
    main()
