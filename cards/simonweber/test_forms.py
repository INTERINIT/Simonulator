"""Execute actual bounded 8086 GET/POST form preparation, never a live site."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from urllib.parse import parse_qs, urlsplit

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'work/tools/weber-test-deps'))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16
from unicorn.x86_const import *

WRAPPER = '''bits 16
cpu 8086
org 0
%define WEB_HTTP_FORMS 1
jmp near start
dw html_buffer,html_length,wf_supported,wf_count,wf_fields,wf_action_url
dw wf_request_url,weber_form_label,wf_current,prepare,flags,http_plain,wf_pending
dw wf_is_post,wf_request_body,wf_body_length,wf_state,wf_state_end
start:
call web_forms_scan
hlt
prepare:
call web_form_prepare
pushf
pop word [flags]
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
html_buffer times 8193 db 0
weber_page times 2048 db 0
fetched_url db 'https://example.test/user/login',0
flags dw 0ffffh
'''


def assemble():
    with tempfile.TemporaryDirectory(prefix='weber-forms-') as temp:
        source = Path(temp) / 'test.asm'
        binary = source.with_suffix('.bin')
        source.write_text(WRAPPER, encoding='ascii')
        subprocess.run([str(ROOT/'msys64/usr/bin/nasm.exe'), '-f', 'bin', '-I', str(HERE)+'/',
                        str(source), '-o', str(binary)], check=True)
        return binary.read_bytes()


def parse(binary, html, plain=False):
    vm = Uc(UC_ARCH_X86, UC_MODE_16)
    vm.mem_map(0, 0x100000)
    base = 0x20000
    vm.mem_write(base, binary)
    # NASM's initial jmp is the three-byte near form.
    at = struct.unpack_from('<18H', binary, 3)
    if isinstance(html, str):
        html = html.encode('utf-8')
    assert len(html) <= 8192
    vm.mem_write(base+at[0], html+b'\0')
    vm.mem_write(base+at[1], struct.pack('<H', len(html)))
    vm.mem_write(base+at[11], bytes([plain]))
    for reg in (UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS):
        vm.reg_write(reg, base//16)
    vm.reg_write(UC_X86_REG_SP, 0xfffe)
    vm.reg_write(UC_X86_REG_EFLAGS, 0x202)
    vm.emu_start(base, base+len(binary), count=2000000)
    return vm, base, at


def main():
    binary = assemble()
    html = '''<html><form action="/user/operate/login" method="get">
      <input type="text" name="account"><input type="password" name="password">
      <input type="submit" value="Login"></form></html>'''
    vm, base, at = parse(binary, html)
    assert vm.mem_read(base+at[2], 1) == b'\1'
    assert vm.mem_read(base+at[3], 1) == b'\2'
    z = lambda offset, size=256: bytes(vm.mem_read(base+offset, size)).split(b'\0')[0]
    assert z(at[5]) == b'https://example.test/user/operate/login'
    assert z(at[4]+2) == b'account'
    assert z(at[4]+130+2) == b'password'
    assert vm.mem_read(base+at[4]+130, 1) == b'\1'
    vm.mem_write(base+at[4]+34, b'USER +&?=\0')
    vm.mem_write(base+at[4]+130+34, b'fake%secret\r\n\0')
    vm.emu_start(base+at[9], base+len(binary), count=2000000)
    assert struct.unpack('<H', vm.mem_read(base+at[10], 2))[0] & 1 == 0
    request = z(at[6], 1024).decode('ascii')
    assert parse_qs(urlsplit(request).query) == {'account': ['USER +&?='], 'password': ['fake%secret\r\n']}
    assert '\r' not in request and '\n' not in request
    assert vm.mem_read(base+at[13], 1) == b'\0'
    assert vm.mem_read(base+at[15], 2) == b'\0\0'
    print('PASS real 8086 login form, private request URL, percent encoding')
    for markup in (
        '<form action="/x" method="put"><input name="x"></form>',
        '<form action="/x" method="postfix"><input name="x"></form>',
        '<form action="/x" method="get extra"><input name="x"></form>',
        '<form action="/x" method="post" enctype="multipart/form-data"><input name="x"></form>',
        '<form action="/x" method="get" enctype="text/plain"><input name="x"></form>',
        '<form action="/x" method="post" enctype="application/x-www-form-urlencoded extra"><input name="x"></form>',
        '<form><input name="'+('x'*33)+'"></form>',
        '<form>'+''.join('<input name="x">' for _ in range(5))+'</form>',
        '<form action="javascript:alert(1)"><input name="x"></form>',
        '<form><input type="hidden" name="x"></form>',
    ):
        cpu, origin, index = parse(binary, markup)
        assert cpu.mem_read(origin+index[2], 1) == b'\0', markup
    print('PASS unsupported method/encoding, oversized/too many fields, unsafe action and no editable fields fail closed')
    cpu, origin, index = parse(binary, "<FORM ACTION='/login?old=1' METHOD=GET><input NAME=account VALUE='A B'><input type=hidden name=token value=abc></FORM>")
    assert cpu.mem_read(origin+index[3], 1) == b'\2'
    assert cpu.mem_read(origin+index[4]+130, 1) == b'\2'
    cpu.emu_start(origin+index[9], origin+len(binary), count=2000000)
    request = bytes(cpu.mem_read(origin+index[6], 1024)).split(b'\0')[0].decode()
    assert request == 'https://example.test/login?account=A+B&token=abc', request
    print('PASS mixed case, quoted/unquoted attributes, hidden fields, action-query replacement')

    post = '''<form action="/user/chat/operate/sendGroupMsg?groupId=1&amp;groupType=1#ignored"
      method="PoSt" enctype="Application/X-WWW-Form-Urlencoded">
      <input type=text name=message><input type=submit value=Send></form>'''
    cpu, origin, index = parse(binary, post)
    assert cpu.mem_read(origin+index[2], 1) == b'\1'
    assert cpu.mem_read(origin+index[13], 1) == b'\1'
    assert cpu.mem_read(origin+index[3], 1) == b'\1'
    cpu.emu_start(origin+index[9], origin+len(binary), count=2000000)
    assert not struct.unpack('<H', cpu.mem_read(origin+index[10], 2))[0] & 1
    expected_action = b'https://example.test/user/chat/operate/sendGroupMsg?groupId=1&groupType=1'
    assert bytes(cpu.mem_read(origin+index[6], 1024)).split(b'\0')[0] == expected_action
    assert bytes(cpu.mem_read(origin+index[14], 1024)).split(b'\0')[0] == b'message='
    assert struct.unpack('<H', cpu.mem_read(origin+index[15], 2))[0] == 8
    assert cpu.mem_read(origin+index[12], 1) == b'\1'

    # PCE replaces the foreground process; only wf_state survives. Simulate
    # editing a genuinely empty field and restoring that saved block into a
    # new process. Method/action must survive alongside the 130-byte records.
    fake_message = 'local fake +&=? 中文\r\n'
    cpu.mem_write(origin+index[4]+34, fake_message.encode('utf-8')+b'\0')
    saved = bytes(cpu.mem_read(origin+index[16], index[17]-index[16]))
    assert index[16] <= index[13] < index[17]
    restored, fresh, layout = parse(binary, '<form><input name=placeholder></form>')
    assert restored.mem_read(fresh+layout[13], 1) == b'\0'
    restored.mem_write(fresh+layout[16], saved)
    restored.emu_start(fresh+layout[9], fresh+len(binary), count=2000000)
    assert not struct.unpack('<H', restored.mem_read(fresh+layout[10], 2))[0] & 1
    assert bytes(restored.mem_read(fresh+layout[6], 1024)).split(b'\0')[0] == expected_action
    body = bytes(restored.mem_read(fresh+layout[14], 1024)).split(b'\0')[0]
    assert parse_qs(body.decode('ascii')) == {'message': [fake_message]}
    assert struct.unpack('<H', restored.mem_read(fresh+layout[15], 2))[0] == len(body)
    assert b'\r' not in body and b'\n' not in body
    assert not layout[16] <= layout[14] < layout[17]
    print('PASS POST action query/fragment, empty message, UTF-8/body encoding and method preserved across PCE state restore')

    def request(markup):
        cpu, origin, index = parse(binary, markup)
        assert cpu.mem_read(origin+index[2], 1) == b'\1', markup
        cpu.emu_start(origin+index[9], origin+len(binary), count=2000000)
        assert not struct.unpack('<H', cpu.mem_read(origin+index[10], 2))[0] & 1
        return bytes(cpu.mem_read(origin+index[6], 1024)).split(b'\0')[0].decode('ascii')

    four = '<form action=/test>'+''.join(f'<input name=f{i} value=v{i}>' for i in range(4))
    four += '<input type=submit value=Go><input disabled name=ignored><input></form>'
    assert parse_qs(urlsplit(request(four)).query) == {f'f{i}': [f'v{i}'] for i in range(4)}
    markup = '''<form action=/test><input autofocus readonly name=ok value=yes>
       <input disabled name=skip value=no><input name=skip2 disabled="false" value=no>
       <input name=skip3 disabled><input type=submit value=Send></form>'''
    assert request(markup) == 'https://example.test/test?ok=yes'
    print('PASS four fields plus Submit, boolean attributes and disabled controls omitted')
    markup = '''<form action=/test><input name="a&amp;b" value="A&amp;B&#x2b;C&#32;D&quot;&#39;">
      <input type=hidden name="t&#111;ken" value="X&lt;Y&gt;Z"></form>'''
    assert parse_qs(urlsplit(request(markup)).query) == {'a&b': ['A&B+C D"\''], 'token': ['X<Y>Z']}
    markup = '<form><input name=unicode value="中文"></form>'
    assert parse_qs(urlsplit(request(markup)).query) == {'unicode': ['中文']}
    print('PASS attribute entities decoded once, hidden tokens and UTF-8 bytes encoded correctly')

    # The 1024-byte request buffer is smaller than four maximally escaped
    # field records. Overflow must fail without touching the following UI
    # label or marking a partial request as ready to send.
    markup = '<form>'+''.join('<input name="'+('n'*31)+'" value="'+('#'*95)+'">' for _ in range(4))+'</form>'
    cpu, origin, index = parse(binary, markup)
    assert cpu.mem_read(origin+index[2], 1) == b'\1'
    label_before = bytes(cpu.mem_read(origin+index[7], 64))
    cpu.emu_start(origin+index[9], origin+len(binary), count=2000000)
    assert struct.unpack('<H', cpu.mem_read(origin+index[10], 2))[0] & 1
    assert cpu.mem_read(origin+index[12], 1) == b'\0'
    assert bytes(cpu.mem_read(origin+index[7], 64)) == label_before
    assert parse_qs(urlsplit(request('<form><input name="'+('n'*31)+'" value="'+('v'*95)+'"></form>')).query) == {'n'*31: ['v'*95]}
    for markup in ('<form><input name="'+('n'*32)+'"></form>',
                   '<form><input name=x value="'+('v'*96)+'"></form>'):
        cpu, origin, index = parse(binary, markup)
        assert cpu.mem_read(origin+index[2], 1) == b'\0'
    print('PASS exact field limits and oversized encoded GET fails without request/label overflow')

    # Three maximally escaped fields plus the fourth yield exactly 1018
    # bytes, including separators. A following escape may not spill its
    # trailing hex digit into the body length or neighboring UI label.
    prefix = '<form method=post action="/send?keep=yes#strip">'
    prefix += ''.join('<input name="'+('n'*31)+'" value="'+('#'*95)+'">' for _ in range(3))
    for last_value, expected_ok in (('v'*32, True), ('v'*29+'#', True),
                                    ('v'*33, False), ('v'*30+'#', False)):
        markup = prefix+'<input name="'+('m'*31)+'" value="'+last_value+'"></form>'
        cpu, origin, index = parse(binary, markup)
        assert cpu.mem_read(origin+index[2], 1) == b'\1'
        label_before = bytes(cpu.mem_read(origin+index[7], 64))
        cpu.emu_start(origin+index[9], origin+len(binary), count=2000000)
        failed = bool(struct.unpack('<H', cpu.mem_read(origin+index[10], 2))[0] & 1)
        assert failed != expected_ok
        assert bytes(cpu.mem_read(origin+index[7], 64)) == label_before
        assert bytes(cpu.mem_read(origin+index[14]+1018, 6)) == b'\0'*6
        assert cpu.mem_read(origin+index[12], 1) == bytes([expected_ok])
        if expected_ok:
            body = bytes(cpu.mem_read(origin+index[14], 1024)).split(b'\0')[0]
            assert len(body) == 1018
            assert struct.unpack('<H', cpu.mem_read(origin+index[15], 2))[0] == 1018
            assert bytes(cpu.mem_read(origin+index[6], 1024)).split(b'\0')[0] == b'https://example.test/send?keep=yes'
            assert parse_qs(body.decode('ascii'))['m'*31] == [last_value]
            # Reusing the builder after a success must not leave the previous
            # request pending if the next edit exceeds the encoding budget.
            cpu.mem_write(origin+index[4]+3*130+34, b'v'*33+b'\0')
            cpu.emu_start(origin+index[9], origin+len(binary), count=2000000)
            assert struct.unpack('<H', cpu.mem_read(origin+index[10], 2))[0] & 1
        assert cpu.mem_read(origin+index[12], 1) == b'\0'
        assert cpu.mem_read(origin+index[15], 2) == b'\0\0'
        assert cpu.mem_read(origin+index[6], 1) == b'\0'
        assert cpu.mem_read(origin+index[14], 1) == b'\0'
    assert request('<form method="" enctype=""><input name=x value=y></form>') == 'https://example.test/user/login?x=y'
    print('PASS POST exact 1018-byte body, escape-boundary overflow, clean retry failure and empty-attribute defaults')

    genuine = '<form action=/real><input name=real value=ok></form>'
    fake = '<form action=/fake><input name=fake value=bad></form>'
    for prefix in (
        '<!-- comment > ' + fake + ' -->',
        '<script>var example = "' + fake + '";</script>',
        '<STYLE>text: "' + fake + '";</STYLE>',
        '<textarea>' + fake + '</textarea>',
        '<head><title>Title</title><script>"</head>' + fake + '"</script></head>',
    ):
        assert request(prefix + genuine) == 'https://example.test/real?real=ok', prefix
    for markup in (genuine, '{"message": "' + genuine + '"}'):
        cpu, origin, index = parse(binary, markup, plain=True)
        assert cpu.mem_read(origin+index[2], 1) == b'\0'
        assert cpu.mem_read(origin+index[3], 1) == b'\0'
    for malformed in (
        '<!-- > ' + genuine,
        '<script>' + genuine,
        '<form ' + ('x' * 255) + ' method=post><input name=bad></form>',
        '<form action="/test" method="' + ('g' * 241) + '"><input name=bad></form>',
        '<form><input name=x value="unterminated></form>',
        '<form><input name=x value="&#0;"></form>',
    ):
        cpu, origin, index = parse(binary, malformed)
        assert cpu.mem_read(origin+index[2], 1) == b'\0', malformed
    print('PASS plain/JSON inert, comments/rawtext/head ignored, malformed/truncated tags fail closed')


if __name__ == '__main__':
    main()
