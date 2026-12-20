"""Build an OPTIONAL card font; never changes ROM, browser code or card images.

GNU Unifont 16.0.04 compiled glyphs are used under the SIL Open Font License.
The transformed font is named SimonWeber CJK Subset, not an official Unifont
release. Downloaded source files and provenance stay outside the product.
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
from pathlib import Path
import struct
import urllib.request

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
VERSION = "16.0.04"
BASE = f"https://unifoundry.com/pub/unifont/unifont-{VERSION}/font-builds/"
RANGES = ((0x2000, 0x206F), (0x3000, 0x303F), (0x3400, 0x4DBF),
          (0x4E00, 0x9FFF), (0xF900, 0xFAFF), (0xFF00, 0xFFEF))
# Observed official-release bytes are pinned for reproducible redistribution.
# An upstream change must be reviewed, not silently accepted as this release.
EXPECTED_SHA256 = {
    "unifont-16.0.04.hex.gz": "f9c8c7802453f47be02677176aeac2342ee96d354fad7a26cedcce48e68e1d9f",
    "unifont-16.0.04.bdf.gz": "4a1689c0065666ac70e1310420ce67d7fa3dcf83c1a2e1e6b2c115aa22deb3cf",
    "LICENSE.txt": "1e74cb82bf476843e97c2596297b04219b1a7e51f7238944a8c031cb9401fa87",
}


def fetch(url: str, target: Path, download: bool) -> bytes:
    if not target.exists():
        if not download:
            raise SystemExit(f"Missing {target}; run with --download to obtain {url}")
        target.parent.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(url, timeout=60) as response:
            data = response.read(8 * 1024 * 1024 + 1)
        if len(data) > 8 * 1024 * 1024:
            raise ValueError("Font source exceeds the 8 MiB input bound")
        target.write_bytes(data)
    return target.read_bytes()


def native_bitmap(raw: bytes) -> bytes:
    """Clockwise display transform: NAV row j, bit k = source[k][15-j].

    Unifont's 8px glyphs are centered inside the 16px cell, preserving their
    original ink. Fonts remain monochrome masks, not rendered webpage images.
    """
    if len(raw) == 16:
        rows = [byte << 4 for byte in raw]
    elif len(raw) == 32:
        rows = [int.from_bytes(raw[i:i+2], "big") for i in range(0, 32, 2)]
    else:
        raise ValueError(f"Unsupported glyph size: {len(raw)} bytes")
    result = bytearray()
    for j in range(16):
        word = 0
        for k in range(16):
            word |= ((rows[k] >> j) & 1) << (15-k)
        result.extend(word.to_bytes(2, "big"))
    return bytes(result)


def missing_bitmap() -> bytes:
    rows = [0, 0x7FFE] + [0x4002] * 12 + [0x7FFE, 0]
    return b"".join(row.to_bytes(2, "big") for row in rows)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--download", action="store_true")
    parser.add_argument("--cache", type=Path,
                        default=ROOT / "work/analysis/simonweber-unicode-assets")
    parser.add_argument("--output", type=Path, default=HERE / "unicode-font")
    args = parser.parse_args()
    hex_name = f"unifont-{VERSION}.hex.gz"
    bdf_name = f"unifont-{VERSION}.bdf.gz"
    sources = {}
    for name, url in ((hex_name, BASE+hex_name), (bdf_name, BASE+bdf_name),
                      ("LICENSE.txt", "https://unifoundry.com/LICENSE.txt")):
        data = fetch(url, args.cache / name, args.download)
        digest = hashlib.sha256(data).hexdigest()
        if digest != EXPECTED_SHA256[name]:
            raise ValueError(f"Unexpected upstream bytes for {name}: {digest}")
        sources[name] = {"url": url, "sha256": digest}
    license_text = (args.cache / "LICENSE.txt").read_text(encoding="utf-8")
    if "SIL Open Font License" not in license_text:
        raise ValueError("Downloaded license does not identify the expected OFL")
    bdf = gzip.decompress((args.cache / bdf_name).read_bytes()).decode("utf-8")
    copyrights = [line for line in bdf.splitlines() if line.startswith("COPYRIGHT ")]
    if not copyrights:
        raise ValueError("Official compiled BDF lacks its copyright metadata")
    glyphs = {}
    text = gzip.decompress((args.cache / hex_name).read_bytes()).decode("ascii")
    for line in text.splitlines():
        code, mask = line.split(":", 1)
        point = int(code, 16)
        if any(first <= point <= last for first, last in RANGES):
            glyphs[point] = native_bitmap(bytes.fromhex(mask))
    header = struct.pack("<4sHHHHI", b"SWU1", 1, 32, len(RANGES), 0, 64)
    directory = bytearray()
    pixels = bytearray()
    absent = []
    for first, last in RANGES:
        directory.extend(struct.pack("<HHI", first, last, 64+len(pixels)))
        for point in range(first, last+1):
            if point not in glyphs:
                absent.append(point)
            pixels.extend(glyphs.get(point, missing_bitmap()))
    assert len(header) + len(directory) == 64
    output = header + directory + pixels
    assert len(output) == 912448
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "SWCJK16.FNT").write_bytes(output)
    notice = ("SimonWeber CJK Subset (16x16), derived from GNU Unifont " + VERSION +
              "\nSelected license: SIL Open Font License version 1.1.\n"
              "Transformation: selected Unicode ranges, centered narrow glyphs, "
              "rotated native Simon bitmap order.\n"
              "This is not an unchanged official Unifont release.\n\n" +
              "\n".join(copyrights) + "\n\n" + license_text)
    (args.output / "SWFONT.TXT").write_text(notice, encoding="utf-8")
    provenance = {"name": "SimonWeber CJK Subset", "upstream_version": VERSION,
                  "selected_license": "OFL-1.1", "sources": sources,
                  "copyright_metadata": copyrights,
                  "ranges": [[hex(a), hex(b)] for a, b in RANGES],
                  "missing_slots": [f"U+{point:04X}" for point in absent],
                  "font_bytes": len(output),
                  "font_sha256": hashlib.sha256(output).hexdigest()}
    (args.output / "provenance.json").write_text(
        json.dumps(provenance, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Built {args.output / 'SWCJK16.FNT'}: {len(output)} bytes, "
          f"{len(absent)} unavailable slots replaced with a visible box")
    print(f"SHA256 {provenance['font_sha256']}")


if __name__ == "__main__":
    main()
