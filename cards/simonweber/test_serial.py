"""Execute the actual 8086 UART ownership code with an 8250/PIC/IVT model.

No instruction in web_uart_save/open/close is stubbed. Only IN/OUT and DOS
get/set-vector system calls are modelled, so ordering and DLAB errors surface.
"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "work/tools/weber-test-deps"))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR, UC_HOOK_INSN
from unicorn.x86_const import (
    UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CS, UC_X86_REG_DS,
    UC_X86_REG_ES, UC_X86_REG_SS, UC_X86_REG_SP, UC_X86_REG_DX,
    UC_X86_REG_EFLAGS, UC_X86_INS_IN, UC_X86_INS_OUT,
)

WRAPPER = """bits 16
cpu 8086
org 0
jmp short start
dw uart_owned, result
start:
call web_uart_save
call web_uart_open
; Another live subsystem changes IRQ5 while we own IRQ3.
in al,21h
xor al,20h
out 21h,al
call web_uart_close
call web_ticks
mov [result],ax
hlt
%include "weber_serial.inc"
result dw 0
"""


def main():
    with tempfile.TemporaryDirectory(prefix="weber-serial-") as temp:
        source = Path(temp) / "test.asm"
        output = Path(temp) / "test.bin"
        source.write_text(WRAPPER, encoding="ascii")
        subprocess.run([str(ROOT / "msys64/usr/bin/nasm.exe"), "-f", "bin",
                        "-I", str(HERE) + "/", str(source), "-o", str(output)], check=True)
        binary = output.read_bytes()
    owned, result = struct.unpack_from("<2H", binary, 2)
    for lcr in (3, 0x1e, 0x83, 0x9b):
        for pic in (0, 8, 0xc7, 0xff):
            vm = Uc(UC_ARCH_X86, UC_MODE_16)
            vm.mem_map(0, 0x100000)
            base = 0x20000
            vm.mem_write(base, binary)
            vm.mem_write(0x46c, b"\x34\x12")
            for reg in (UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS):
                vm.reg_write(reg, base // 16)
            vm.reg_write(UC_X86_REG_SP, 0xfffe)
            vm.reg_write(UC_X86_REG_EFLAGS, 0x202)
            uart = {"lcr": lcr, "ier": 5, "mcr": 9, "dll": 12, "dlm": 1, "pic": pic}
            original = dict(uart)
            vector = [0x3456, 0x789a]
            original_vector = list(vector)

            def receive(_cpu, port, size, _user):
                assert size == 1
                if port == 0x21:
                    return uart["pic"]
                names = {0x2fb: "lcr", 0x2fc: "mcr"}
                if port == 0x2f8:
                    assert uart["lcr"] & 0x80
                    return uart["dll"]
                if port == 0x2f9:
                    return uart["dlm" if uart["lcr"] & 0x80 else "ier"]
                assert port in names, hex(port)
                return uart[names[port]]

            def send(_cpu, port, size, value, _user):
                assert size == 1
                if port == 0x21:
                    uart["pic"] = value
                    return
                names = {0x2fb: "lcr", 0x2fc: "mcr"}
                if port == 0x2f8:
                    assert uart["lcr"] & 0x80
                    uart["dll"] = value
                elif port == 0x2f9:
                    uart["dlm" if uart["lcr"] & 0x80 else "ier"] = value
                else:
                    assert port in names, hex(port)
                    uart[names[port]] = value

            def interrupt(cpu, number, _user):
                assert number == 0x21, number
                ax = cpu.reg_read(UC_X86_REG_AX)
                if ax == 0x350b:
                    cpu.reg_write(UC_X86_REG_BX, vector[0])
                    cpu.reg_write(UC_X86_REG_ES, vector[1])
                elif ax == 0x250b:
                    vector[:] = [cpu.reg_read(UC_X86_REG_DX), cpu.reg_read(UC_X86_REG_DS)]
                else:
                    raise AssertionError(hex(ax))

            vm.hook_add(UC_HOOK_INSN, receive, None, 1, 0, UC_X86_INS_IN)
            vm.hook_add(UC_HOOK_INSN, send, None, 1, 0, UC_X86_INS_OUT)
            vm.hook_add(UC_HOOK_INTR, interrupt)
            vm.emu_start(base, base + len(binary), count=50000)
            original["pic"] ^= 0x20
            assert uart == original, (uart, original)
            assert vector == original_vector
            assert vm.mem_read(base + owned, 1) == b"\0"
            assert vm.mem_read(base + result, 2) == b"\x34\x12"
            assert vm.reg_read(UC_X86_REG_DS) == base // 16
            assert vm.reg_read(UC_X86_REG_EFLAGS) & 0x200
    print("PASS: 16 actual-8086 UART/IRQ3 restore cases, including DLAB, PIC isolation, TSR vector, BIOS ticks")


if __name__ == "__main__":
    main()
