"""Execute the actual 8086 HTTP parser and serial line reader with UART stubs.

Only the byte/tick transport is stubbed: HTTP status/header/body instructions,
decimal parsing, CRLF consumption and timeout branches execute in Unicorn.
"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "work/tools/weber-test-deps"))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_AX, UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES,
    UC_X86_REG_SS, UC_X86_REG_SP, UC_X86_REG_IP, UC_X86_REG_SI,
    UC_X86_REG_EFLAGS,
)

WRAPPER = """bits 16
cpu 8086
org 0
%define WEB_BODY_MAX 8192
%define WEB_HTTP_PROGRESS 1
%define WEB_HTTP_FORMS 1
jmp short start
dw html_buffer, html_length, http_status, result
dw web_get_byte, web_ticks, web_idle, web_send_string
dw rx_overflow, canary
dw progress_calls, progress_bytes
dw wf_pending,wf_is_post,wf_body_length,wf_request_url,wf_request_body
start:
call weber_http_get
mov [result], ax
hlt
%include "weber_http.inc"
canary times 16 db 0a5h
%include "weber_serial.inc"
html_lower:
cmp al, 'A'
jb .done
cmp al, 'Z'
ja .done
add al, 32
.done:
ret
web_http_progress:
push ax
inc word [progress_calls]
mov ax,[html_length]
mov [progress_bytes],ax
pop ax
ret
progress_calls dw 0
progress_bytes dw 0
result dw 0ffffh
weber_url db 'http://simon.local/test?q=A+B',0
wf_pending db 0
wf_is_post db 0
wf_body_length dw 0
wf_request_url times 1024 db 0
wf_request_body times 1024 db 0
"""


def assemble():
    with tempfile.TemporaryDirectory(prefix="weber-http-") as temp:
        source = Path(temp) / "test.asm"
        output = Path(temp) / "test.bin"
        source.write_text(WRAPPER, encoding="ascii")
        subprocess.run([str(ROOT / "msys64/usr/bin/nasm.exe"), "-f", "bin", "-I", str(HERE) + "/",
            str(source), "-o", str(output)], check=True)
        return output.read_bytes()


def parse(binary, wire, *, gap=0, pauses=None, send_fail=False, overflow=False, initial_tick=0,
          form=None, declared_length=None):
    offsets = struct.unpack_from("<10H", binary, 2)
    vm = Uc(UC_ARCH_X86, UC_MODE_16)
    vm.mem_map(0, 0x100000)
    base = 0x20000
    vm.mem_write(base, binary)
    for reg in (UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS):
        vm.reg_write(reg, base // 16)
    vm.reg_write(UC_X86_REG_SP, 0xfffe)
    vm.reg_write(UC_X86_REG_EFLAGS, 0x202)
    if overflow:
        vm.mem_write(base + offsets[8], b"\x01")
    if form is not None:
        method, url, request_body = form
        pending, is_post, body_length, request_url, body_buffer = struct.unpack_from('<5H', binary, 26)
        vm.mem_write(base + pending, b'\x01')
        vm.mem_write(base + is_post, bytes([method]))
        vm.mem_write(base + request_url, url + b'\0')
        vm.mem_write(base + body_buffer, request_body + b'\0')
        vm.mem_write(base + body_length, struct.pack('<H', len(request_body) if declared_length is None else declared_length))
    sent = bytearray()
    tick, position = initial_tick, 0
    available = initial_tick
    pauses = dict(pauses or {})
    addresses = {base + offsets[i]: i for i in range(4, 8)}

    def return_near(cpu):
        sp = cpu.reg_read(UC_X86_REG_SP)
        ip = struct.unpack("<H", cpu.mem_read(base + sp, 2))[0]
        cpu.reg_write(UC_X86_REG_SP, (sp + 2) & 0xffff)
        cpu.reg_write(UC_X86_REG_IP, ip)

    def carry(cpu, value):
        flags = cpu.reg_read(UC_X86_REG_EFLAGS)
        cpu.reg_write(UC_X86_REG_EFLAGS, (flags & ~1) | int(value))

    def hook(cpu, address, _size, _user):
        nonlocal tick, position, available
        which = addresses.get(address)
        if which == 4:
            if position in pauses:
                available += pauses.pop(position)
            if position < len(wire) and tick >= available:
                cpu.reg_write(UC_X86_REG_AX, (cpu.reg_read(UC_X86_REG_AX) & 0xff00) | wire[position])
                position += 1
                available = tick + gap
                carry(cpu, False)
            else:
                carry(cpu, True)
            return_near(cpu)
        elif which == 5:
            cpu.reg_write(UC_X86_REG_AX, tick & 0xffff)
            return_near(cpu)
        elif which == 6:
            tick += 1
            return_near(cpu)
        elif which == 7:
            si = cpu.reg_read(UC_X86_REG_SI)
            text = bytes(cpu.mem_read(base + si, 1024)).split(b"\0", 1)[0]
            sent.extend(text)
            cpu.reg_write(UC_X86_REG_SI, si + len(text) + 1)
            carry(cpu, send_fail)
            return_near(cpu)

    vm.hook_add(UC_HOOK_CODE, hook)
    vm.emu_start(base, base + len(binary), count=4000000)
    code = struct.unpack("<H", vm.mem_read(base + offsets[3], 2))[0]
    assert code != 0xffff, "Parser did not return within its instruction budget"
    length = struct.unpack("<H", vm.mem_read(base + offsets[1], 2))[0]
    assert length <= 8192
    status = struct.unpack("<H", vm.mem_read(base + offsets[2], 2))[0]
    body = bytes(vm.mem_read(base + offsets[0], length))
    assert bytes(vm.mem_read(base + offsets[9], 16)) == b"\xa5" * 16, "Body buffer overwrite"
    if code == 0:
        assert bytes(vm.mem_read(base + offsets[0] + length, 1)) == b"\0"
        count_addr, length_addr = struct.unpack_from('<2H', binary, 22)
        assert struct.unpack('<H', vm.mem_read(base+count_addr, 2))[0] == length+1
        assert struct.unpack('<H', vm.mem_read(base+length_addr, 2))[0] == length
    return code, status, body, bytes(sent), position


def main():
    binary = assemble()
    valid = b"HTTP/1.0 200 OK\r\nContent-Length: 5\r\nContent-Type: text/plain\r\n\r\n\nA+B!"
    for gap in (0, 1, 2):
        code, status, body, sent, position = parse(binary, valid, gap=gap)
        assert (code, status, body, position) == (0, 200, b"\nA+B!", len(valid))
        assert sent.startswith(b"GET http://simon.local/test?q=A+B HTTP/1.0\r\n")
        assert sent.endswith(b"X-Simon-Max-Bytes: 8192\r\n\r\n")
    assert parse(binary, valid, gap=1, initial_tick=65520)[:3] == (0, 200, b"\nA+B!")
    print("PASS CRLF, paced/fragmented response, LF body prefix, URL plus byte and BIOS tick wrap")

    action = b'http://simon.local/send?groupId=1&groupType=1'
    for payload in (b'', b'message=a', b'message=A+B%2B%26%25', b'x' * 1018):
        code, _, _, sent, _ = parse(binary, valid, form=(1, action, payload))
        assert code == 0
        headers, body = sent.split(b'\r\n\r\n', 1)
        assert headers.startswith(b'POST ' + action + b' HTTP/1.0\r\n')
        assert b'Content-Type: application/x-www-form-urlencoded\r\n' in headers
        assert headers.endswith(b'Content-Length: ' + str(len(payload)).encode())
        assert body == payload
    get_form = parse(binary, valid, form=(0, action, b'ignored'))[3]
    assert get_form.startswith(b'GET ' + action + b' HTTP/1.0\r\n')
    assert get_form.endswith(b'\r\n\r\n') and b'Content-Length' not in get_form
    for method, payload, length in ((2, b'', 0), (1, b'x' * 1019, 1019),
                                    (1, b'a\0b', 3), (1, b'ab', 1), (1, b'a', 2)):
        result = parse(binary, valid, form=(method, action, payload), declared_length=length)
        assert result[0] == 12 and result[3] == b''
    print('PASS POST wire encoding, action query, exact length, empty/max bodies and fail-before-send validation')

    for status in (200, 204, 301, 404, 500, 502):
        response = f"HTTP/1.0 {status} Status\r\nContent-Length: 3\r\n\r\n".encode() + b"ERR"
        assert parse(binary, response)[:3] == (0, status, b"ERR")
    assert parse(binary, b"HTTP/1.1 204 Empty\r\ncOnTeNt-LeNgTh:\t0\r\n\r\n")[:3] == (0, 204, b"")
    print("PASS non-200 status retained, zero body, case-insensitive Content-Length and optional whitespace")

    for length in (0, 1, 8192):
        response = f"HTTP/1.0 200 OK\r\nContent-Length: {length}\r\n\r\n".encode() + b"X" * length
        assert parse(binary, response)[:3] == (0, 200, b"X" * length)
    assert parse(binary, b"HTTP/1.0 200 OK\r\nContent-Length: 8193\r\n\r\n")[0] == 13
    print("PASS body boundaries and oversized Content-Length reject without buffer overwrite")

    malformed = [
        b"HTgarbage 200 OK\r\nContent-Length: 0\r\n\r\n",
        b"HTTP/2.0 200 OK\r\nContent-Length: 0\r\n\r\n",
        b"HTTP/1.0 20 OK\r\nContent-Length: 0\r\n\r\n",
        b"HTTP/1.0 200x OK\r\nContent-Length: 0\r\n\r\n",
        b"HTTP/1.0 999 Bad\r\nContent-Length: 0\r\n\r\n",
        b"HTTP/1.0 100 Continue\r\nContent-Length: 0\r\n\r\n",
        b"HTTP/1.0 200 OK\r\nOther: value\r\n\r\n",
        b"HTTP/1.0 200 OK\r\nContent-Length: 1x\r\n\r\nX",
        b"HTTP/1.0 200 OK\r\nContent-Length: 65536\r\n\r\n",
        b"HTTP/1.0 200 OK\r\nContent-Length: -1\r\n\r\n",
        b"HTTP/1.0 200 OK\r\nContent-Length: 0\r\nContent-Length: 1\r\n\r\nX",
        b"HTTP/1.0 200 OK\r\nContent-Length: 0\r\nTransfer-Encoding: chunked\r\n\r\n",
        b"HTTP/1.0 200 OK\r\nContent-Length: 0\0evil\r\n\r\n",
        b"HTTP/1.0 200 OK\r\nBroken Header\r\nContent-Length: 0\r\n\r\n",
        b"HTTP/1.0 200 OK\r\nX: " + b"x" * 253 + b"\r\nContent-Length: 0\r\n\r\n",
        b"HTTP/1.0 200 OK\r\n" + b"X: y\r\n" * 33 + b"Content-Length: 0\r\n\r\n",
    ]
    for response in malformed:
        assert parse(binary, response)[0] == 12, response[:120]
    duplicate = b"HTTP/1.0 200 OK\r\nContent-Length: 1\r\nContent-Length: 1\r\n\r\nX"
    assert parse(binary, duplicate)[:3] == (0, 200, b"X")
    print("PASS invalid status/framing, transfer encoding, duplicate conflict, NUL and header bounds")

    assert parse(binary, valid, send_fail=True)[0] == 10
    assert parse(binary, b"")[0] == 11
    assert parse(binary, valid, pauses={0: 1200})[0] == 11
    assert parse(binary, valid, pauses={valid.index(b"Content-Length"): 547})[0] == 11
    assert parse(binary, valid, pauses={valid.index(b"\r\n\r\n") + 4: 365})[0] == 11
    assert parse(binary, valid[:-1])[0] == 11
    assert parse(binary, valid, overflow=True)[0] == 11
    assert parse(binary, b"HTTP/1.0 200 OK\r\nContent-Length: 0\r\n\r\n", overflow=True)[0] == 11
    print("PASS send/first-byte/header/body timeout, truncated body and receive-overflow reporting")


if __name__ == "__main__":
    main()
