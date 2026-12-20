"""Execute optional Unicode helpers as actual 8086 code with bounded DOS I/O."""
from pathlib import Path
import gzip
import hashlib
import random
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "work/tools/weber-test-deps"))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR
from unicorn.x86_const import *
from build_unicode_font import RANGES, native_bitmap

NAMES = ("weber_utf8_decode", "weber_utf8_encode", "weber_unicode_width",
         "weber_unicode_open", "weber_unicode_close", "weber_unicode_glyph",
         "weber_unicode_draw", "input_buffer", "output_buffer", "web_zoom",
         "nav_serv", "sw_missing_glyph", "sw_font_cache", "sw_font_ranges")
WRAPPER = """bits 16
cpu 8086
org 0
dw %s
%%include "weber_unicode.inc"
web_service:
    int 99h
    ret
weber_ui_glyph_width:
    mov ax,6
    ret
web_zoom dw 0
nav_serv times 36 db 0
input_buffer times 128 db 0
output_buffer times 128 db 0a5h
""" % ",".join(NAMES)


def assemble():
    with tempfile.TemporaryDirectory(prefix="weber-unicode-") as temp:
        source, output = Path(temp)/"test.asm", Path(temp)/"test.bin"
        source.write_text(WRAPPER, encoding="ascii")
        subprocess.run([str(ROOT / "msys64/usr/bin/nasm.exe"), "-f", "bin",
                        "-I", str(HERE)+"/", str(source), "-o", str(output)],
                       check=True)
        return output.read_bytes()


class Machine:
    def __init__(self, binary, font=None):
        self.binary = binary
        self.address = dict(zip(NAMES, struct.unpack_from("<14H", binary)))
        self.vm = Uc(UC_ARCH_X86, UC_MODE_16)
        self.vm.mem_map(0, 0x100000)
        self.base = 0x20000
        self.vm.mem_write(self.base, binary)
        self.font, self.position, self.opened = font, 0, False
        self.calls, self.paints = [], []
        self.fail_read = False
        self.vm.hook_add(UC_HOOK_INTR, self.interrupt)

    def flag(self, carry):
        flags = self.vm.reg_read(UC_X86_REG_EFLAGS)
        self.vm.reg_write(UC_X86_REG_EFLAGS, (flags | 1) if carry else (flags & ~1))

    def interrupt(self, vm, interrupt, _):
        ax = vm.reg_read(UC_X86_REG_AX)
        if interrupt == 0x99:
            assert ax == 0x0B
            request = struct.unpack("<18H", vm.mem_read(self.base+self.address["nav_serv"], 36))
            address = request[4]*16 + request[5]
            header = bytes(vm.mem_read(address, 5))
            width, rows, mode = struct.unpack("<HHB", header)
            self.paints.append((request[2], request[3], request[6], header,
                                bytes(vm.mem_read(address+5, width*rows))))
            return
        assert interrupt == 0x21, f"Unexpected interrupt {interrupt:02x}"
        function = ax >> 8
        bx, cx, dx = (vm.reg_read(reg) for reg in
                      (UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX))
        self.calls.append((function, bx, cx, dx))
        self.flag(False)
        if function == 0x3D:
            self.opened = self.font is not None
            self.flag(not self.opened)
            vm.reg_write(UC_X86_REG_AX, 5 if self.opened else 2)
            self.position = 0
        elif function == 0x3E:
            self.opened = False
        elif function == 0x42:
            assert self.opened and bx == 5 and ax & 255 == 0
            self.position = (cx << 16) | dx
            vm.reg_write(UC_X86_REG_AX, self.position & 0xFFFF)
            vm.reg_write(UC_X86_REG_DX, self.position >> 16)
        elif function == 0x3F:
            assert self.opened and bx == 5
            if self.fail_read:
                self.flag(True)
                vm.reg_write(UC_X86_REG_AX, 5)
                return
            part = self.font[self.position:self.position+cx]
            target = vm.reg_read(UC_X86_REG_DS)*16+dx
            vm.mem_write(target, part)
            vm.reg_write(UC_X86_REG_AX, len(part))
            self.position += len(part)
        else:
            raise AssertionError(f"Unexpected DOS function {function:02x}")

    def call(self, name, **registers):
        vm = self.vm
        for reg in (UC_X86_REG_CS, UC_X86_REG_DS):
            vm.reg_write(reg, self.base // 16)
        vm.reg_write(UC_X86_REG_SS, 0x3000)
        vm.reg_write(UC_X86_REG_SP, 0xFFF0)
        vm.reg_write(UC_X86_REG_ES, 0x4000)
        vm.mem_write(0x3FFF0, struct.pack("<H", 0xFFF0))
        for key, value in registers.items():
            vm.reg_write(globals()["UC_X86_REG_"+key.upper()], value)
        vm.emu_start(self.base+self.address[name], self.base+0xFFF0, count=100000)
        assert vm.reg_read(UC_X86_REG_IP) == 0xFFF0, "Instruction budget exhausted"
        assert vm.reg_read(UC_X86_REG_SP) == 0xFFF2, "Stack imbalance"
        assert vm.reg_read(UC_X86_REG_DS) == self.base//16
        assert vm.reg_read(UC_X86_REG_ES) == 0x4000
        return vm.reg_read(UC_X86_REG_AX)

    def decode(self, value):
        start = self.address["input_buffer"]
        self.vm.mem_write(self.base+start, value+b"\0")
        result = self.call("weber_utf8_decode", si=start, bx=start+len(value))
        return result, self.vm.reg_read(UC_X86_REG_SI)-start, self.vm.reg_read(UC_X86_REG_EFLAGS)&1

    def encode(self, value):
        start = self.address["output_buffer"]
        self.vm.mem_write(self.base+start, b"\xa5"*128)
        self.call("weber_utf8_encode", ax=value, di=start)
        length = self.vm.reg_read(UC_X86_REG_CX)
        assert self.vm.reg_read(UC_X86_REG_DI) == start+length
        assert self.vm.mem_read(self.base+start+length, 1)[0] == 0xA5
        return bytes(self.vm.mem_read(self.base+start, length))


def font_offset(point):
    offset = 64
    for first, last in RANGES:
        if first <= point <= last:
            return offset+(point-first)*32
        offset += (last-first+1)*32
    raise ValueError(point)


def native_paint(long_axis, short_axis, header, pixels):
    """Run the unchanged original NAV bitmap routine, not a graphics mock."""
    image = (ROOT / "work/analysis/nav-unpack/nav.exe").read_bytes()[0xE00:]
    vm = Uc(UC_ARCH_X86, UC_MODE_16)
    vm.mem_map(0, 0x200000)
    vm.mem_write(0, image)
    vm.mem_write(0xB8000, b"\xff"*0x4000)
    vm.mem_write(0x71000, header+pixels)
    vm.mem_write(0x98000, struct.pack("<7H", 0, 0x8000, long_axis, short_axis,
                                    0x1000, 0x7000, 1))
    vm.reg_write(UC_X86_REG_CS, 0xE14)
    vm.reg_write(UC_X86_REG_SS, 0x9000)
    vm.reg_write(UC_X86_REG_SP, 0x8000)
    vm.reg_write(UC_X86_REG_DS, 0x7000)
    vm.emu_start(0xE20E, 0x80000, count=100000)
    assert vm.reg_read(UC_X86_REG_CS) == 0x8000
    return bytes(vm.mem_read(0xB8000, 0x4000))


def main():
    binary = assemble()
    font_path = HERE / "unicode-font/SWCJK16.FNT"
    if not font_path.exists():
        raise SystemExit("First run build_unicode_font.py --download")
    font = font_path.read_bytes()
    assert len(font) == 912448
    machine = Machine(binary, font)
    points = [0, 1, 32, 65, 126, 127, 128, 0x7FF, 0x800, 0x4E2D,
              0xD7FF, 0xE000, 0xFFFD, 0xFFFF]
    rng = random.Random(8086)
    points += [rng.randrange(0x10000) for _ in range(400)]
    for point in points:
        if 0xD800 <= point <= 0xDFFF:
            assert machine.encode(point) == b"\xef\xbf\xbd"
        else:
            expected = chr(point).encode("utf-8")
            assert machine.encode(point) == expected, hex(point)
            assert machine.decode(expected) == (point, len(expected), 0), hex(point)
    assert machine.decode(b"")[2] == 1
    for bad in (b"\x80", b"\xc0\x80", b"\xc1\xbf", b"\xe0\x80\x80",
                b"\xed\xa0\x80", b"\xf4\x90\x80\x80", b"\xff", b"\xe4\xb8",
                b"\xe4X\xad", b"\xc2"):
        point, consumed, carry = machine.decode(bad)
        assert point == 0xFFFD and 0 < consumed <= len(bad) and carry == 0, bad
    assert machine.decode("😀".encode()) == (0xFFFD, 4, 0)
    print("PASS: UTF-8 roundtrips, surrogates, overlongs, invalid/truncated input and non-BMP fallback")

    for first, last in RANGES:
        for point in (first, last):
            machine.call("weber_unicode_glyph", ax=point)
            ptr = machine.vm.reg_read(UC_X86_REG_SI)
            assert bytes(machine.vm.mem_read(machine.base+ptr, 32)) == font[font_offset(point):font_offset(point)+32]
    # The second lookup is a cache hit: no DOS calls, including no new seek.
    machine.call("weber_unicode_glyph", ax=0x4E2D)
    count = len(machine.calls)
    machine.call("weber_unicode_glyph", ax=0x4E2D)
    assert len(machine.calls) == count
    assert any(call[0] == 0x42 and call[2] != 0 for call in machine.calls), "No >64KB seek tested"
    machine.call("weber_unicode_close")
    assert not machine.opened
    assert machine.call("weber_unicode_open") == 0
    print("PASS: all font-range endpoints, 32-bit card seeks, bounded reads, cache hit, close/reopen")

    for invalid_font in (None, b"", b"WRONG"+font[5:], font[:16]):
        test = Machine(binary, invalid_font)
        test.call("weber_unicode_glyph", ax=0x4E2D)
        assert test.vm.reg_read(UC_X86_REG_SI) == test.address["sw_missing_glyph"]
    machine.fail_read = True
    machine.call("weber_unicode_glyph", ax=0x4E30)
    assert machine.vm.reg_read(UC_X86_REG_SI) == machine.address["sw_missing_glyph"]
    count = len(machine.calls)
    machine.call("weber_unicode_glyph", ax=0x4E31)
    assert len(machine.calls) == count, "Card I/O failure should not repeat per glyph"
    machine.fail_read = False
    machine.call("weber_unicode_close")
    assert machine.call("weber_unicode_open") == 0
    print("PASS: missing/bad/truncated font and card I/O errors return a safe visible fallback")

    for zoom, size in ((0, 16), (1, 32)):
        machine.vm.mem_write(machine.base+machine.address["web_zoom"], struct.pack("<H", zoom))
        assert machine.call("weber_unicode_width", ax=0x4E2D) == size
        assert machine.call("weber_unicode_width", ax=65) == 6
        machine.call("weber_unicode_draw", ax=0x4E2D, bx=17, cx=85)
        long_axis, short_axis, mode, header, pixels = machine.paints[-1]
        assert (long_axis, short_axis, mode) == (85, 200-17-size, 1)
        assert struct.unpack("<HHB", header) == (size//8, size, 0)
        vr = native_paint(long_axis, short_axis, header, pixels)
        # Compare every portrait pixel to independently decoded Unifont source.
        hex_text = gzip.decompress((ROOT / "work/analysis/simonweber-unicode-assets/unifont-16.0.04.hex.gz").read_bytes()).decode("ascii")
        original = bytes.fromhex(next(row.split(":")[1] for row in hex_text.splitlines() if row.startswith("4E2D:")))
        factor = size//16
        for y in range(640):
            for x in range(200):
                native_y = 199-x
                offset = ((native_y & 1)*0x2000 + (native_y//2)*80 + y//8)
                actual = not bool(vr[offset] & (0x80 >> (y & 7)))
                expected = False
                if 17 <= x < 17+size and 85 <= y < 85+size:
                    gy, gx = (y-85)//factor, (x-17)//factor
                    expected = bool(original[gy*2+gx//8] & (0x80 >> (gx & 7)))
                assert actual == expected, (zoom, x, y)
        count = len(machine.paints)
        machine.call("weber_unicode_draw", ax=0x4E2D, bx=200-size+1, cx=85)
        machine.call("weber_unicode_draw", ax=0x4E2D, bx=0, cx=640-size+1)
        assert len(machine.paints) == count, "Out-of-panel glyph must not reach NAV"
    print("PASS: actual original NAV glyph painting; exact source-pixel comparison at 16/32px and panel bounds")
    print(f"Optional helper test image: {len(binary)} bytes including {32*34} byte glyph cache")


if __name__ == "__main__":
    main()
