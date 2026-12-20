"""Run the original NAV rectangle code against SimonWeber's real bar geometry.

Requires the user's locally unpacked NAV.EXE, not a redistributed ROM fixture.
NAV load-image CD3E subtracts 16 - (top & 7) from height, then SARs the result
by four without clamping it.  A 14-pixel box at top 65 or 17 therefore gives
the D1BA middle-word loop FFFFh iterations, walking beyond CGA's 16 KiB.
Those transient bank-wide XORs are the vertical stripes seen during Refresh.
The product uses a 16-pixel box; the exact safe boundary is 15 at either top.
"""

from dataclasses import dataclass
from pathlib import Path
import re
import struct
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'work/tools/weber-test-deps'))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.x86_const import (
    UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_IP,
    UC_X86_REG_SP, UC_X86_REG_SS,
)

NAV_PATH = ROOT / 'work/analysis/nav-unpack/nav.exe'
NAV_BASE = 0x20000
RECTANGLE = 0xCD3E
MIDDLE_LOOP = 0xD1BA
CGA_BASE = 0xB8000
CGA_END = CGA_BASE + 0x4000


@dataclass
class DrawResult:
    writes: int = 0
    outside: int = 0
    loop_visits: int = 0


def load_nav():
    """Load only original executable bytes; reject an unexpected test fixture."""
    original = NAV_PATH.read_bytes()
    assert original[:2] == b'MZ', 'Expected the original DOS NAV.EXE'
    header_bytes = struct.unpack_from('<H', original, 8)[0] * 16
    image = original[header_bytes:]
    assert image[RECTANGLE:RECTANGLE + 8] == bytes.fromhex('55 8b ec 83 ec 20 56 57')
    assert image[0xCDED:0xCDF7] == bytes.fromhex('8b 46 fe b1 04 d3 f8 89 46 f2')
    assert image[0xD1B7:0xD1BE] == bytes.fromhex('8b 46 f2 21 c0 74 67')
    return image


def draw_rectangle(image, top, height, short=180, span=160, flags=2):
    """Call the real 8086 far routine, observing every guest video write."""
    vm = Uc(UC_ARCH_X86, UC_MODE_16)
    vm.mem_map(0, 0x100000)
    vm.mem_write(NAV_BASE, image)
    vm.mem_write(0x1000, b'\xf4')  # Far-return sentinel: HLT at 0100:0000.
    # Initialize the full segment to make wraparound writes observable too.
    vm.mem_write(CGA_BASE, b'\xff' * 0x10000)
    vm.reg_write(UC_X86_REG_CS, 0x2CD1)
    vm.reg_write(UC_X86_REG_IP, 0x002E)
    vm.reg_write(UC_X86_REG_DS, 0x4000)
    vm.reg_write(UC_X86_REG_ES, 0x4000)
    vm.reg_write(UC_X86_REG_SS, 0x7000)
    vm.reg_write(UC_X86_REG_SP, 0xF000)
    vm.mem_write(0x7F000, struct.pack('<7H', 0, 0x100, top, short, height, span, flags))
    result = DrawResult()

    def wrote_memory(_vm, _access, address, size, _value, _data):
        if CGA_BASE <= address < CGA_BASE + 0x10000:
            result.writes += 1
            if address + size > CGA_END:
                result.outside += 1

    def visited_loop(_vm, _address, _size, _data):
        result.loop_visits += 1

    vm.hook_add(UC_HOOK_MEM_WRITE, wrote_memory)
    vm.hook_add(UC_HOOK_CODE, visited_loop,
                begin=NAV_BASE + MIDDLE_LOOP, end=NAV_BASE + MIDDLE_LOOP)
    vm.emu_start(NAV_BASE + RECTANGLE, 0x1001, count=5_000_000)
    assert vm.reg_read(UC_X86_REG_CS) == 0x100, 'Native rectangle failed to return'
    return result


def nasm_number(value):
    value = value.strip()
    return int(value[:-1], 16) if value.lower().endswith('h') else int(value, 0)


def actual_bar_geometry():
    """Read the product declaration, including its fullscreen top override."""
    source = (HERE / 'weber_ui.inc').read_text(encoding='utf-8')
    objects = source.split('\nweb_objects:\n', 1)[1].split('\nweb_hit_objects:', 1)[0]
    records = re.findall(r'^\s*WEB_OBJ\s+([^;\n]+)', objects, re.MULTILINE)
    matches = [(index, record.split(',')) for index, record in enumerate(records)
               if record.split(',', 1)[0].strip() == 'WEB_BAR']
    assert len(matches) == 1, 'Expected exactly one declared WEB_BAR object'
    index, fields = matches[0]
    flags, top, short, height, span = map(nasm_number, fields[1:6])
    # Fail loudly if the full-view layout changes rather than silently testing
    # an obsolete hard-coded height or y coordinate.
    full = source.split('web_ui_apply_layout:', 1)[-1]
    top_overrides = re.findall(
        rf'mov\s+word\s+\[web_objects\+{index}\*34\+4\],\s*([0-9a-fA-Fx]+h?)', full)
    assert len(top_overrides) == 1, 'Expected one fullscreen WEB_BAR top override'
    height_overrides = re.findall(
        rf'mov\s+word\s+\[web_objects\+{index}\*34\+8\],\s*([0-9a-fA-Fx]+h?)', full)
    assert not height_overrides, 'Update this regression for a fullscreen height override'
    return ((top, height, short, span, flags),
            (nasm_number(top_overrides[0]), height, short, span, flags))


def main():
    image = load_nav()
    for top in (65, 17):
        broken = draw_rectangle(image, top, 14)
        assert broken == DrawResult(131392, 98304, 65536), (top, broken)
        print(f'Legacy top={top} height=14: {broken.writes} video writes, '
              f'{broken.outside} outside CGA (reproduced)')
        for height in (15, 16):
            safe = draw_rectangle(image, top, height)
            expected_writes = 320 if height == 15 else 322
            assert safe == DrawResult(expected_writes, 0, 1), (top, height, safe)

    for view, geometry in zip(('normal', 'full'), actual_bar_geometry()):
        top, height, short, span, flags = geometry
        minimum = 16 - (top & 7)
        assert height >= minimum, f'{view} WEB_BAR height {height} < native minimum {minimum}'
        result = draw_rectangle(image, top, height, short, span, flags)
        assert result.outside == 0, (view, result)
        assert result.loop_visits < 32, (view, result)
        print(f'Actual {view} WEB_BAR top={top} height={height}: '
              f'{result.writes} video writes, no CGA overrun')
    print('PASS: original NAV code, unsafe reproduction, 15/16-pixel boundary, actual UI records')


if __name__ == '__main__':
    main()
