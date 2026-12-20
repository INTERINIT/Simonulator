"""Run the real 8086 URL resolver against RFC-style and hostile references."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from urllib.parse import urljoin

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "work/tools/weber-test-deps"))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16
from unicorn.x86_const import (
    UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS,
    UC_X86_REG_SP, UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_SI,
    UC_X86_REG_DI, UC_X86_REG_BP, UC_X86_REG_CX, UC_X86_REG_DX,
    UC_X86_REG_EFLAGS,
)

WRAPPER = """bits 16
cpu 8086
org 0
jmp short start
dw href, base_url, output, result, before, after
start:
call web_resolve_link
pushf
pop word [result]
hlt
%include "weber_links.inc"
href times 256 db 0
base_url times 256 db 0
before times 16 db 0a5h
output times 256 db 0cch
after times 16 db 05ah
result dw 0ffffh
"""


def assemble():
    with tempfile.TemporaryDirectory(prefix="weber-links-") as temp:
        source = Path(temp) / "test.asm"
        binary = Path(temp) / "test.bin"
        source.write_text(WRAPPER, encoding="ascii")
        subprocess.run([str(ROOT / "msys64/usr/bin/nasm.exe"), "-f", "bin", "-I", str(HERE) + "/",
            str(source), "-o", str(binary)], check=True)
        return binary.read_bytes()


def resolve(binary, href, base_url="http://a/b/c/d;p?q#old", alias=None):
    offsets = struct.unpack_from("<6H", binary, 2)
    vm = Uc(UC_ARCH_X86, UC_MODE_16)
    vm.mem_map(0, 0x100000)
    base = 0x20000
    vm.mem_write(base, binary)
    for text, offset in ((href, offsets[0]), (base_url, offsets[1])):
        data = text.encode("ascii") if isinstance(text, str) else text
        assert len(data) <= 255
        vm.mem_write(base + offset, data + b"\0")
    for reg in (UC_X86_REG_CS, UC_X86_REG_DS):
        vm.reg_write(reg, base // 16)
    # ABI promises DS-only data pointers: exercise different SS and ES.
    vm.reg_write(UC_X86_REG_SS, 0x3000)
    vm.reg_write(UC_X86_REG_ES, 0x4000)
    vm.reg_write(UC_X86_REG_SP, 0xfffe)
    vm.reg_write(UC_X86_REG_EFLAGS, 0x202)
    target = offsets[0] if alias == "href" else offsets[1] if alias == "base" else offsets[2]
    registers = {
        UC_X86_REG_AX: 0x1234, UC_X86_REG_BX: offsets[1], UC_X86_REG_CX: 0x5678,
        UC_X86_REG_DX: 0x9abc, UC_X86_REG_SI: offsets[0], UC_X86_REG_DI: target,
        UC_X86_REG_BP: 0xdef0,
    }
    for reg, value in registers.items():
        vm.reg_write(reg, value)
    previous = bytes(vm.mem_read(base + target, 256))
    vm.emu_start(base, base + len(binary), count=1000000)
    flags = struct.unpack("<H", vm.mem_read(base + offsets[3], 2))[0]
    assert flags != 0xffff, "Resolver failed to return"
    assert all(vm.reg_read(reg) == value for reg, value in registers.items()), "ABI register clobber"
    assert bytes(vm.mem_read(base + offsets[4], 16)) == b"\xa5" * 16
    assert bytes(vm.mem_read(base + offsets[5], 16)) == b"\x5a" * 16
    if flags & 1:
        assert bytes(vm.mem_read(base + target, 256)) == previous, "Failure changed caller URL"
        return None
    result = bytes(vm.mem_read(base + target, 256)).split(b"\0", 1)[0]
    assert len(result) <= 239
    return result.decode("ascii")


def main():
    binary = assemble()
    base = "http://a/b/c/d;p?q"
    normal = ["g", "./g", "g/", "/g", "?y", "g?y", "#s", "g#s", "g?y#s",
        ";x", "g;x", "g;x?y#s", "", ".", "./", "..", "../", "../g", "../..", "../../",
        "../../g", "../../../g", "../../../../g", "/./g", "/../g", "g.", ".g", "g..", "..g",
        "./../g", "./g/.", "g/./h", "g/../h", "g;x=1/./y", "g;x=1/../y", "g?y/./x", "g#s/../x"]
    for href in normal:
        expected = urljoin(base, href)
        actual = resolve(binary, href, base)
        assert actual == expected, (href, actual, expected)
    print("PASS RFC-style relative paths, query/fragment references and literal dot segment removal")

    cases = [
        ("HTTPS://Example.COM/A+B?Q=Case#Frag", "invalid-base", "HTTPS://Example.COM/A+B?Q=Case#Frag"),
        ("//Other.Example/P?q=A+B", "hTtPs://Base.Example/a/b", "hTtPs://Other.Example/P?q=A+B"),
        ("//Other.Example", "https://Base.Example/a", "https://Other.Example/"),
        ("x", "http://example.test", "http://example.test/x"),
        ("?q=1", "http://example.test?old#f", "http://example.test/?q=1"),
        ("#New", "http://example.test/a?Q=Old#old", "http://example.test/a?Q=Old#New"),
        ("", "http://example.test/a?Q=Old#old", "http://example.test/a?Q=Old"),
        ("/a//b/../c/", "http://base.test/a", "http://base.test/a//c/"),
        ("./a:b", "http://example.test/", "http://example.test/a:b"),
        ("/%2e/%2E%2e/A", "http://example.test/", "http://example.test/%2e/%2E%2e/A"),
        ("next?a=1&amp;b=2&#38;c=3&#x26;d=A&#43;B", "http://base.test/dir/file", "http://base.test/dir/next?a=1&b=2&c=3&d=A+B"),
        ("?x=&unknown;", "http://base.test/", "http://base.test/?x=&unknown;"),
        ("?x=&apos;", "http://base.test/", "http://base.test/?x='"),
    ]
    for href, base, expected in cases:
        for alias in (None, "href", "base"):
            actual = resolve(binary, href, base, alias)
            assert actual == expected, (href, base, alias, actual, expected)
    print("PASS absolute/scheme-relative URLs, host-only bases, case/plus preservation, entities and aliased output")

    invalid = ["javascript:alert(1)", "JavaScript:alert(1)", "java&#115;cript:alert(1)",
        "mailto:a@b", "ftp://a/b", "data:text/plain,test", "g:h", "http:g", "http:///a", "https://",
        "http://user:pass@example.test/", "x\r\nInjected:1", "x y", "x\t", "x\\y", "x\x7f", "x\x80",
        "?x=&#0;", "?x=&#10;", "?x=&#x0D;", "?x=&#32;", "?x=&#x20AC;", "?x=&quot;", "?x=&lt;", "?x=&gt;"]
    for href in invalid:
        data = href.encode("latin-1")
        assert resolve(binary, data) is None, href
    assert resolve(binary, "/a", "ftp://example.test/") is None
    prefix = "http://a/"
    assert resolve(binary, prefix + "x" * (239 - len(prefix))) == prefix + "x" * (239 - len(prefix))
    assert resolve(binary, prefix + "x" * (240 - len(prefix))) is None
    # Normalization may shorten a merged path which temporarily exceeds 239.
    base = "http://a/" + "x" * 200 + "/file"
    assert resolve(binary, "../" + "y" * 35, base) == "http://a/" + "y" * 35
    assert resolve(binary, "z" * 40 + "/../../y", base) == "http://a/y"
    assert resolve(binary, "http://a/" + "x" * 238 + "/..") == "http://a/"
    print("PASS forbidden schemes/controls, ASCII entity bounds, destination guard bytes and 239-byte limit")


if __name__ == "__main__":
    main()
