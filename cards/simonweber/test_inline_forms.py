"""Actual 8086 form-to-HTML placeholders and hit-range regression, no NAV UI.

Only local synthetic values are used. This executes the same parser/control
hooks as the guest, including two native font advance tables and reflow.
"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "work/tools/weber-test-deps"))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16
from unicorn.x86_const import *
from test_html import native_widths

WRAPPER = '''bits 16
cpu 8086
org 0
%define WEB_HTTP_FORMS 1
jmp near start
dw html_buffer,html_length,wf_supported,wf_count,wf_fields
dw document_text,document_length,field_text_start,field_text_end
dw submit_text_start,submit_text_end,text_pixel_limit,text_width_table,widths
dw reparse,http_plain,done,link_text_start,link_text_end,link_count
dw wf_is_post,wf_state,wf_state_end
start:
call web_forms_scan
reparse:
cmp byte [http_plain],0
jne .plain
call weber_parse_html
jmp .done
.plain:
call weber_parse_text
.done:
mov byte [done],1
hlt
%include "weber_html.inc"
%include "weber_links.inc"
%include "weber_forms.inc"
web_prefix_nocase:
push ax
.loop:
cmp byte [bx],0
je .good
lodsb
call html_lower
cmp al,[bx]
jne .bad
inc bx
jmp .loop
.bad:
stc
jmp .end
.good:
clc
.end:
pop ax
ret
html_length dw 0
http_plain db 0
done db 0
html_buffer times 8193 db 0
weber_page times 2048 db 0
fetched_url db 'https://example.test/user/login',0
widths times 95 db 1
'''


def assemble():
    with tempfile.TemporaryDirectory(prefix="weber-inline-") as temp:
        source = Path(temp, "fixture.asm")
        output = source.with_suffix(".bin")
        source.write_text(WRAPPER, encoding="ascii")
        subprocess.run([str(ROOT / "msys64/usr/bin/nasm.exe"), "-f", "bin", "-I", str(HERE) + "/",
                        str(source), "-o", str(output)], check=True)
        return output.read_bytes()


class Render:
    def __init__(self, binary, markup, font=1, limit=169, plain=False):
        self.binary, self.base, self.widths, self.limit = binary, 0x20000, native_widths(font), limit
        self.at = struct.unpack_from('<23H', binary, 3)
        self.vm = vm = Uc(UC_ARCH_X86, UC_MODE_16)
        vm.mem_map(0, 0x100000)
        vm.mem_write(self.base, binary)
        source = markup.encode('utf-8')
        assert len(source) <= 8192
        vm.mem_write(self.base+self.at[0], source+b'\0')
        vm.mem_write(self.base+self.at[1], struct.pack('<H', len(source)))
        vm.mem_write(self.base+self.at[11], struct.pack('<H', limit))
        vm.mem_write(self.base+self.at[12], struct.pack('<H', self.at[13]))
        vm.mem_write(self.base+self.at[13], bytes(self.widths))
        vm.mem_write(self.base+self.at[15], bytes([plain]))
        for reg in (UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES):
            vm.reg_write(reg, self.base//16)
        vm.reg_write(UC_X86_REG_SS, 0x7000)
        vm.reg_write(UC_X86_REG_SP, 0xfffe)
        vm.reg_write(UC_X86_REG_EFLAGS, 0x202)
        self.run(0)

    def byte(self, index):
        return self.vm.mem_read(self.base+self.at[index], 1)[0]

    def word(self, index):
        return struct.unpack('<H', self.vm.mem_read(self.base+self.at[index], 2))[0]

    def run(self, offset):
        self.vm.mem_write(self.base+self.at[16], b'\0')
        self.vm.emu_start(self.base+offset, self.base+len(self.binary), count=3000000)
        assert self.byte(16) == 1, 'Parser did not finish'
        assert self.vm.reg_read(UC_X86_REG_SP) == 0xfffe, 'Unbalanced control-hook stack'
        size = self.word(6)
        assert size < 8192
        self.text = bytes(self.vm.mem_read(self.base+self.at[5], size)).decode('ascii')
        assert self.vm.mem_read(self.base+self.at[5]+size, 1) == b'\0'
        starts = struct.unpack('<4H', self.vm.mem_read(self.base+self.at[7], 8))
        ends = struct.unpack('<4H', self.vm.mem_read(self.base+self.at[8], 8))
        self.fields = list(zip(starts, ends))
        self.submit = self.word(9), self.word(10)
        for start, end in self.fields+[self.submit]:
            assert 0 <= start <= end <= size
            if start != end:
                label = self.text[start:end]
                assert '\n' not in label, 'An input label wrapped into multiple rows'
                assert label.startswith(' '), 'Native input inset missing'
                assert sum(self.widths[ord(c)-32] for c in label) <= self.limit-6
                assert start and self.text[start-1] == '\n', 'Input top padding missing'
                assert self.text[end:end+2] == '\n\n', 'Input bottom padding missing'

    def labels(self):
        return [self.text[start:end] for start, end in self.fields]

    def edit(self, index, value):
        value = value.encode('ascii')
        assert len(value) <= 95
        self.vm.mem_write(self.base+self.at[4]+index*130+34, value+b'\0')
        self.run(self.at[14])


def main():
    binary = assemble()
    # Public legacy login pages omit value= on their initially empty inputs.
    # An empty value must still generate a visible, nonzero clickable range;
    # otherwise no UI editor can ever be opened to populate the field.
    empty_login = '''<form action="/user/operate/login" method="get">
      <p>Account ID</p><input type="text" name="account"><br>
      <p>Password</p><input type="password" name="password"><br><br>
      <input type="submit" value="Login"></form>'''
    for font in (1, 3):
        for limit in (169, 200):
            empty = Render(binary, empty_login, font, limit)
            assert empty.byte(2) == 1 and empty.byte(3) == 2
            assert empty.labels() == [' (empty)', ' (empty)', '', '']
            assert empty.text[slice(*empty.submit)] == ' Submit'
            assert all(start < end for start, end in empty.fields[:2])
            empty.edit(0, 'local_fixture_only')
            empty.edit(1, 'NOT_A_REAL_PASSWORD')
            assert empty.labels()[0].startswith(' local_')
            assert empty.labels()[1] == ' ********'
            assert 'NOT_A_REAL_PASSWORD' not in empty.text
            empty.edit(0, '')
            empty.edit(1, '')
            assert empty.labels()[:2] == [' (empty)', ' (empty)']
    print('PASS initially empty public-login-shaped inputs remain clickable after edit/clear/reflow')

    empty_post = '''<form method="post" action="/user/chat/operate/sendGroupMsg?groupId=1&amp;groupType=1">
      <input name=message type=text><input type=submit value=Send></form>'''
    for font in (1, 3):
        for limit in (169, 200):
            result = Render(binary, empty_post, font, limit)
            assert result.byte(2) == 1 and result.byte(3) == 1
            assert result.byte(20) == 1
            assert result.at[21] <= result.at[20] < result.at[22]
            assert result.labels() == [' (empty)', '', '', '']
            assert result.text[slice(*result.submit)] == ' Send'
            result.edit(0, 'LOCAL_FAKE_MESSAGE')
            assert result.labels()[0].startswith(' LOCAL_') and result.byte(20) == 1
            assert result.text[slice(*result.submit)] == ' Send'
            result.edit(0, '')
            assert result.labels()[0] == ' (empty)' and result.byte(20) == 1
            assert result.text[slice(*result.submit)] == ' Send'
    print('PASS POST empty/edit/clear fields remain clickable, method persists on reflow and native submit label reads Send')

    page = '''<h1>Local sign in</h1><form action=/login>
      <p>Account</p><input name=account value=demo>
      <p>Password</p><input type=password name=password value=DO_NOT_DISPLAY>
      <input type=hidden name=token value=hidden_secret>
      <input disabled name=disabled value=disabled_secret>
      <input type=submit value=Login></form>'''
    for font in (1, 3):
        for limit in (169, 200):
            result = Render(binary, page, font, limit)
            assert result.labels() == [' demo', ' ********', '', '']
            assert result.text[slice(*result.submit)] == ' Submit'
            assert not any(secret in result.text for secret in ('DO_NOT_DISPLAY', 'hidden_secret', 'disabled_secret'))
            result.edit(0, 'NEW_VALUE')
            assert result.labels()[0] == ' NEW_VALUE' and 'demo' not in result.text
            result.edit(1, 'ANOTHER_SECRET')
            assert result.labels()[1] == ' ********' and 'ANOTHER_SECRET' not in result.text
            result.edit(0, 'W'*95)
            assert len(result.labels()[0]) < 96 and result.labels()[0].strip() == 'W'*len(result.labels()[0].strip())
    print('PASS native-font 169/200px inline fields, one-row truncation, password masking and edit/reflow refresh')

    page = '''<form><input name="a&amp;b" value=first><input name="a&amp;b" value=second>
      <input type=hidden name="a&amp;b" value=hidden><input type=checkbox name="a&amp;b" value=no>
      <input type=submit></form><form><input name="a&amp;b" value=WRONG><input type=submit></form>'''
    result = Render(binary, page)
    assert result.labels() == [' first', ' second', '', ''], result.labels()
    assert result.text.count(' Submit') == 1 and 'WRONG' not in result.text
    page = '<form><input name=x value=first><input type=submit></form>'+('<form></form>'*256)
    page += '<form><input name=x value=WRONG><input type=submit></form>'
    result = Render(binary, page)
    assert result.labels()[0] == ' first' and result.text.count(' Submit') == 1
    print('PASS attribute-entity names, duplicate fields, hidden/checkbox aliases and first-form-only saturation')

    fake = '<form><input name=x value=WRONG><input type=submit></form>'
    genuine = '<form><input name=x value=real><input type=submit></form>'
    for inert in ('<!-- text > '+fake+' -->', '<script>"'+fake+'"</script>',
                  '<textarea>'+fake+'</textarea>', '<style>'+fake+'</style>',
                  '<head>hidden<script>"</head>'+fake+'"</script></head>'):
        result = Render(binary, inert+genuine)
        assert result.labels()[0] == ' real' and result.text.count(' Submit') == 1, result.text
        assert 'WRONG' not in result.text and 'hidden' not in result.text
    result = Render(binary, genuine, plain=True)
    assert result.fields == [(0, 0)]*4 and result.submit == (0, 0)
    result = Render(binary, ('word '*1620)+genuine)
    assert len(result.text) < 8192
    assert result.fields == [(0, 0)]*4 and result.submit == (0, 0)
    print('PASS comment/rawtext/head/plain forms inert and near-full document remains bounded')


if __name__ == '__main__':
    main()
