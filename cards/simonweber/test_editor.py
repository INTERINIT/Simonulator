"""Verify real stock PCE touch input, Done persistence, and browser return.

Without typing, Done attempts an offline dial. --type-a and --keyboard-probe
instead edit a harmless fake URL and verify exact persisted content. No switch
or external site is used. The source card is only read; all guest writes target
its disposable test-run copy. Keyboard probes contain no real credentials.
"""
from pathlib import Path
import argparse
import os
import shutil
import struct
import subprocess
import time


def card_url(path):
    """Read only WEBURL.TXT from the test card's CardTrick FAT12 volume."""
    image=path.read_bytes()
    volume=0x2000
    sector,cluster_sectors,reserved,fats,entries=struct.unpack_from('<HBHBH',image,volume+11)
    fat_sectors=struct.unpack_from('<H',image,volume+22)[0]
    assert sector==512 and cluster_sectors>0 and fats in (1,2),'Unexpected FAT12 card'
    root_sector=reserved+fats*fat_sectors
    root_start=volume+root_sector*sector
    data_start=volume+(root_sector+(entries*32+sector-1)//sector)*sector
    fat_start=volume+reserved*sector
    for index in range(entries):
        entry=root_start+index*32
        if image[entry:entry+11]!=b'WEBURL  TXT':
            continue
        cluster=struct.unpack_from('<H',image,entry+26)[0]
        length=struct.unpack_from('<I',image,entry+28)[0]
        assert length<=4096,'Unexpected URL file size'
        content=bytearray()
        visited=set()
        while len(content)<length:
            assert 2<=cluster<0xff0 and cluster not in visited,'Invalid/cyclic FAT12 chain'
            visited.add(cluster)
            at=data_start+(cluster-2)*cluster_sectors*sector
            content.extend(image[at:at+cluster_sectors*sector])
            packed=struct.unpack_from('<H',image,fat_start+cluster+cluster//2)[0]
            cluster=(packed>>4) if cluster&1 else (packed&0xfff)
        return bytes(content[:length]).splitlines()[0].rstrip(b'\x1a')
    raise AssertionError('WEBURL.TXT not found')


def fixture_url(path):
    """Change only the disposable card's URL to a harmless typing fixture."""
    image=bytearray(path.read_bytes())
    volume=0x2000
    sector,cluster_sectors,reserved,fats,entries=struct.unpack_from('<HBHBH',image,volume+11)
    fat_sectors=struct.unpack_from('<H',image,volume+22)[0]
    root_sector=reserved+fats*fat_sectors
    root_start=volume+root_sector*sector
    data_start=volume+(root_sector+(entries*32+sector-1)//sector)*sector
    value=b'http://simon.local/t\r\n'
    for index in range(entries):
        entry=root_start+index*32
        if image[entry:entry+11]!=b'WEBURL  TXT':
            continue
        cluster=struct.unpack_from('<H',image,entry+26)[0]
        assert 2<=cluster<0xff0 and len(value)<=cluster_sectors*sector
        at=data_start+(cluster-2)*cluster_sectors*sector
        image[at:at+len(value)]=value
        struct.pack_into('<I',image,entry+28,len(value))
        path.write_bytes(image)
        return value.rstrip(b'\r\n')
    raise AssertionError('WEBURL.TXT not found in disposable fixture')


def main():
    here=Path(__file__).resolve().parent
    root=here.parents[1]
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--card',type=Path,default=here/'simonweber-1800k.bin')
    parser.add_argument('--timeout',type=int,default=180)
    parser.add_argument('--type-a',action='store_true',help='Use a fake URL and actually tap a keyboard character')
    parser.add_argument('--keyboard-probe',action='store_true',help='Type a fake alphanumeric sample with stock Standard keyboard')
    options=parser.parse_args()
    source=options.card.resolve(strict=True)
    original_url=card_url(source)
    stamp=time.strftime('%Y%m%d-%H%M%S')+'-'+str(os.getpid())
    run=root/'work/analysis'/('weber-editor-'+stamp)
    run.mkdir(parents=True)
    for name in ('cfg','nvram'):
        (run/name).mkdir()
    shutil.copyfile(source,run/'card.bin')
    starting_url=fixture_url(run/'card.bin') if options.type_a or options.keyboard_probe else original_url
    print(run,flush=True)
    args=[str(root/'mame/ibmsimon.exe'),'ibmsimon','-rompath',str(root/'roms'),
          '-skip_gameinfo','-noui_active','-video','none','-sound','none','-nothrottle',
          '-pcmcia','melcard_1800k','-sram',str(run/'card.bin'),
          '-cfg_directory',str(run/'cfg'),'-nvram_directory',str(run/'nvram'),
          '-autoboot_script',str(here/'test_editor.lua')]
    startup=subprocess.STARTUPINFO()
    startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow=0
    with (run/'process.log').open('wb') as output:
        result=subprocess.run(args,cwd=run,env=dict(os.environ,WEBER_EDITOR_RUN=run.as_posix(),
                              WEBER_EDITOR_TYPE_A='1' if options.type_a else '0',
                              WEBER_EDITOR_KEYBOARD_PROBE='1' if options.keyboard_probe else '0',
                              WEBER_PCE_KEYS=(here/'test_pce_keys.lua').as_posix()),
                              stdout=output,stderr=subprocess.STDOUT,timeout=options.timeout,
                              startupinfo=startup,creationflags=subprocess.CREATE_NO_WINDOW)
    log=run/'guest.log'
    if log.exists():
        print(log.read_text(encoding='utf-8',errors='replace'),flush=True)
    assert result.returncode==0,f'MAME failed ({result.returncode}); see {run / "process.log"}'
    report=run/'result.txt'
    assert report.exists(),f'Guest produced no result; see {run}'
    message=report.read_text(encoding='utf-8')
    assert message.startswith('PASS '),message
    if options.keyboard_probe:
        assert (run/'native-keyboard-menu.png').exists()
        assert (run/'native-keyboard-standard.png').exists()
    for name in ('browser-before','browser-menu','native-editor',
                 'browser-after','browser-return-menu'):
        assert (run/f'{name}.png').exists(),f'Missing {name} evidence'
    if not options.type_a and not options.keyboard_probe:
        assert (run/'browser-auto-attempt.png').exists()
    prefix=b'abcxyz019' if options.keyboard_probe else b'a' if options.type_a else b''
    expected_url=prefix+starting_url
    actual_url=card_url(run/'card.bin')
    assert actual_url==expected_url,f'PCE persisted {actual_url!r}, expected {expected_url!r}'
    assert card_url(source)==original_url,'Original card unexpectedly changed'
    print(message.strip(),flush=True)
    print('PASS: persisted FAT12 WEBURL.TXT matches real pen input; source card unchanged',flush=True)


if __name__=='__main__':
    main()
