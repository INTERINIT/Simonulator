"""Execute the actual 8086 PCE handoff with an in-memory DOS filesystem.

This tests file initialization, bounded return, and cleanup. Actual keyboard
touch input is covered separately by the MAME guest tests.
"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'work/tools/weber-test-deps'))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR
from unicorn.x86_const import *

SOURCE = r'''bits 16
cpu 8086
org 0
%define WF_FIELDS 4
%define WF_RECORD 130
%define WF_VALUE 34
jmp near edit
dw edit,restore,wf_fields,launched,failed,wf_supported,wf_is_post
edit:
call web_form_edit
pushf
pop word [failed]
hlt
restore:
call web_form_restore
hlt
weber_ui_launch:
mov byte [launched],1
hlt
wf_record:
xor ah,ah
mov di,WF_RECORD
mul di
add ax,wf_fields
mov di,ax
ret
web_form_label:
web_copy_url:
web_set_page:
weber_ui_set_menu:
weber_make_page:
web_update_interactive:
weber_ui_redraw:
ret
wf_state:
wf_supported db 1
wf_count db 1
wf_current db 0
wf_return_view dw 0
wf_return_zoom dw 0
wf_return_menu dw 0
wf_action_url times 256 db 0
wf_fields times WF_FIELDS*WF_RECORD db 0
wf_is_post db 0
wf_state_end:
html_length dw 0
%define WEB_BODY_MAX 8192
html_buffer times 8193 db 0
fetched_url times 256 db 0
weber_url times 256 db 0
http_plain db 0
weber_stage dw 0
full_screen dw 0
zoom_index dw 0
menu_open dw 0
welcome_text db 0
field_text_start times 4 dw 0
next_page_offset dw 0
page_index dw 0
page_history times 1024 dw 0
launched db 0
failed dw 0
%include "weber_form_editor.inc"
'''


def assemble():
    with tempfile.TemporaryDirectory(prefix='weber-edit-') as temporary:
        source = Path(temporary, 'test.asm')
        output = source.with_suffix('.bin')
        source.write_text(SOURCE, encoding='ascii')
        subprocess.run([str(ROOT / 'msys64/usr/bin/nasm.exe'), '-f', 'bin',
                        '-I', str(HERE) + '/', str(source), '-o', str(output)], check=True)
        return output.read_bytes()


class Guest:
    def __init__(self, binary, value=b'', files=None, short_write=False, post=False):
        self.vm = vm = Uc(UC_ARCH_X86, UC_MODE_16)
        self.base = 0x20000
        self.offsets = struct.unpack_from('<7H', binary, 3)
        self.files = {} if files is None else files.copy()
        self.handles = {}
        self.short_write = short_write
        vm.mem_map(0, 0x100000)
        vm.mem_write(self.base, binary)
        vm.mem_write(self.base + self.offsets[2] + 34, value + b'\0')
        vm.mem_write(self.base + self.offsets[6], bytes([int(post)]))
        for register in (UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS):
            vm.reg_write(register, self.base // 16)
        vm.reg_write(UC_X86_REG_SP, 0xfffe)
        vm.reg_write(UC_X86_REG_EFLAGS, 0x202)
        vm.hook_add(UC_HOOK_INTR, self.interrupt)
        self.binary = binary

    def interrupt(self, vm, number, _):
        assert number == 0x21
        service = vm.reg_read(UC_X86_REG_AH)
        bx, cx, dx = (vm.reg_read(reg) for reg in (UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX))
        address = vm.reg_read(UC_X86_REG_DS) * 16 + dx
        vm.reg_write(UC_X86_REG_EFLAGS, vm.reg_read(UC_X86_REG_EFLAGS) & ~1)
        if service in (0x3c, 0x3d, 0x41):
            name = bytes(vm.mem_read(address, 96)).split(b'\0', 1)[0]
            if service == 0x41:
                self.files.pop(name, None)
                return
            if service == 0x3c:
                self.files[name] = b''
            elif name not in self.files:
                vm.reg_write(UC_X86_REG_EFLAGS, vm.reg_read(UC_X86_REG_EFLAGS) | 1)
                vm.reg_write(UC_X86_REG_AX, 2)
                return
            handle = max([4, *self.handles]) + 1
            self.handles[handle] = [name, 0]
            vm.reg_write(UC_X86_REG_AX, handle)
        elif service == 0x3e:
            del self.handles[bx]
            vm.reg_write(UC_X86_REG_AX, 0)
        elif service in (0x3f, 0x40):
            name, position = self.handles[bx]
            if service == 0x40:
                count = max(0, cx - 1) if self.short_write else cx
                value = bytes(vm.mem_read(address, count))
                original = self.files[name]
                self.files[name] = original[:position] + value + original[position + count:]
            else:
                value = self.files[name][position:position + cx]
                count = len(value)
                if value: vm.mem_write(address, value)
            self.handles[bx][1] += count
            vm.reg_write(UC_X86_REG_AX, count)
        else:
            raise AssertionError(f'Unexpected DOS service {service:02x}')

    def run(self, restore=False):
        self.vm.emu_start(self.base + self.offsets[int(restore)], self.base + len(self.binary), count=200000)

    def byte(self, index):
        return self.vm.mem_read(self.base + self.offsets[index], 1)[0]

    def value(self):
        return bytes(self.vm.mem_read(self.base + self.offsets[2] + 34, 96)).split(b'\0', 1)[0]


def main():
    binary = assemble()
    for initial in (b'', b'demo-user', b'x' * 95):
        guest = Guest(binary, initial)
        guest.run()
        assert guest.byte(3) == 1, 'PCE was not launched'
        assert guest.files[b'D:\\WEBEDIT.TXT'] == (initial or b'\r\n')
        assert not guest.handles, 'Open DOS handles leaked before PCE launch'
        # An untouched empty line must remain an empty form value, not CR/LF.
        for edited, expected in ((b'\r\n', b''), (b'demo42\r\n', b'demo42'),
                                 (b'x' * 100, b'x' * 95)):
            files = guest.files.copy()
            files[b'D:\\WEBEDIT.TXT'] = edited
            resumed = Guest(binary, files=files)
            resumed.run(restore=True)
            assert resumed.value() == expected
            assert not resumed.files, 'Temporary editor files were not deleted'
            assert not resumed.handles, 'Read handles leaked after restore'
    failed = Guest(binary, short_write=True)
    failed.run()
    assert failed.byte(3) == 0
    assert failed.byte(4) & 1
    assert not failed.files and not failed.handles
    post = Guest(binary, post=True)
    post.run()
    assert post.files[b'D:\\WEBSTATE.BIN'].startswith(b'SWFORM04')
    resumed = Guest(binary, files=post.files)
    resumed.run(restore=True)
    assert resumed.byte(6) == 1, 'POST method lost across native PCE editing'
    broken = post.files.copy()
    state = bytearray(broken[b'D:\\WEBSTATE.BIN'])
    state[8 + post.offsets[6] - post.offsets[5]] = 2
    broken[b'D:\\WEBSTATE.BIN'] = bytes(state)
    invalid = Guest(binary, files=broken)
    invalid.run(restore=True)
    assert invalid.byte(5) == 0 and not invalid.files
    print('PASS: empty PCE line, nonempty/95-byte handoff, CRLF/length-bounded restore, cleanup, short-write failure')


if __name__ == '__main__':
    main()
