"""Execute the actual main-module progress routine on an 8086-compatible VM."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[1]
sys.path.insert(0,str(ROOT/'work/tools/weber-test-deps'))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16
from unicorn.x86_const import *

source=(HERE/'weber_main.asm').read_text(encoding='utf-8')
routine=source.split('web_http_progress:',1)[1].split('web_set_page:',1)[0]
wrapper='''bits 16
cpu 8086
org 0
jmp short start
dw html_length,http_length,progress_percent,progress_tick,ticks,calls,painted
start:
call web_http_progress
hlt
web_ticks:
mov ax,[ticks]
ret
weber_ui_set_progress:
mov [painted],ax
inc word [calls]
ret
html_length dw 0
http_length dw 0
progress_percent dw 0
progress_tick dw 0
ticks dw 0
calls dw 0
painted dw 0ffffh
web_http_progress:
'''+routine
with tempfile.TemporaryDirectory(prefix='weber-progress-') as tmp:
    path=Path(tmp)
    (path/'test.asm').write_text(wrapper,encoding='ascii')
    subprocess.run([str(ROOT/'msys64/usr/bin/nasm.exe'),'-f','bin',str(path/'test.asm'),'-o',str(path/'test.bin')],check=True)
    code=(path/'test.bin').read_bytes()
addresses=struct.unpack_from('<7H',code,2)

def run(received,total,previous,last_tick,tick):
    vm=Uc(UC_ARCH_X86,UC_MODE_16)
    vm.mem_map(0,0x100000)
    base=0x20000
    vm.mem_write(base,code)
    for reg in (UC_X86_REG_CS,UC_X86_REG_DS,UC_X86_REG_ES,UC_X86_REG_SS):
        vm.reg_write(reg,base//16)
    vm.reg_write(UC_X86_REG_SP,0xfffe)
    registers={UC_X86_REG_AX:0x1234,UC_X86_REG_BX:0x2345,UC_X86_REG_CX:0x3456,
               UC_X86_REG_DX:0x4567,UC_X86_REG_SI:0x5678,UC_X86_REG_DI:0x6789}
    for reg,value in registers.items(): vm.reg_write(reg,value)
    vm.reg_write(UC_X86_REG_EFLAGS,0x247)
    for offset,value in zip(addresses,(received,total,previous,last_tick,tick,0,0xffff)):
        vm.mem_write(base+offset,struct.pack('<H',value))
    vm.emu_start(base,base+len(code),count=5000)
    assert all(vm.reg_read(reg)==value for reg,value in registers.items())
    assert vm.reg_read(UC_X86_REG_EFLAGS)&0x247==0x247
    return tuple(struct.unpack('<H',vm.mem_read(base+offset,2))[0] for offset in addresses)

assert run(1,100,0,0,1)[5:]==(0,0xffff), 'rate limit'
assert run(50,100,0,0,6)[2:]==(50,6,6,1,50)
assert run(51,100,50,6,8)[5:]==(0,0xffff), 'rate limit after paint'
assert run(50,100,50,0,6)[5:]==(0,0xffff), 'unchanged percentage'
assert run(100,100,50,6,7)[5:]==(1,100), 'completion must not wait'
assert run(0,0,0,0,1)[5:]==(1,100), 'empty HTTP body'
assert run(8191,8192,0,0,6)[5:]==(1,99), '16-bit multiply overflow'
assert run(8192,8192,0,0,6)[5:]==(1,100)
assert run(40,100,0,65534,5)[5:]==(1,40), 'BIOS tick wrap'
assert run(2,0xffff,0,0,6)[5:]==(0,0xffff), 'unknown Content-Length'
print('PASS: actual 8086 progress math, rate limiting, completion, 8192-byte limit, tick wrap and register/flag preservation')
