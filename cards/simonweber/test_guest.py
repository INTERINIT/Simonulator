"""Run the real ROM, card EXE, NAV UI, BIOS RF, UART and web switch together."""
from pathlib import Path
import os
import shutil
import subprocess
import time
import argparse

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
run = ROOT/'work/analysis'/('simonweber-e2e-'+time.strftime('%H%M%S'))
run.mkdir(parents=True)
parser = argparse.ArgumentParser()
parser.add_argument('--follow', action='store_true')
parser.add_argument('--hotplug', action='store_true')
parser.add_argument('--fullscreen', action='store_true')
parser.add_argument('--card', type=Path, default=HERE/'simonweber-1800k.bin')
parser.add_argument('--expect', default='SimonWeber')
parser.add_argument('--port', type=int, default=5675)
parser.add_argument('--switch', type=Path, default=ROOT/'amps-switch/Simon_AMPS_Switch.exe')
options = parser.parse_args()
for name in ('cfg','nvram'):
    (run/name).mkdir()
shutil.copyfile(options.card, run/'card.bin')
env = dict(os.environ, WEBER_TEST_RUN=run.as_posix(),
           WEBER_TEST_FOLLOW=str(int(options.follow or options.hotplug)),
           WEBER_TEST_HOTPLUG=str(int(options.hotplug)))
env['WEBER_TEST_FULLSCREEN'] = str(int(options.fullscreen))
print(run, flush=True)
startup = subprocess.STARTUPINFO()
startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
startup.wShowWindow = 0
switch = subprocess.Popen([str(options.switch.resolve()), '--port', str(options.port)], cwd=run,
                          creationflags=subprocess.CREATE_NO_WINDOW, startupinfo=startup)
try:
    args = [str(ROOT/'mame/ibmsimon.exe'), 'ibmsimon', '-rompath', str(ROOT/'roms'),
            '-skip_gameinfo', '-noui_active', '-video','none','-sound','none', '-throttle',
            '-bitb',f'socket.127.0.0.1:{options.port}','-pcmcia','melcard_1800k','-sram',str(run/'card.bin'),
            '-cfg_directory',str(run/'cfg'),'-nvram_directory',str(run/'nvram'),
            '-autoboot_script',str(HERE/'test_guest.lua')]
    with (run/'process.log').open('wb') as output:
        result = subprocess.run(args,cwd=run,env=env,stdout=output,stderr=subprocess.STDOUT,
                                timeout=330,creationflags=subprocess.CREATE_NO_WINDOW)
    print((run/'guest.log').read_text(), flush=True)
    assert result.returncode==0, result.returncode
    assert (run/'received.html').exists(), 'Guest did not complete HTTP reception; see guest.log'
    expected = b'Link works' if options.follow and not options.hotplug else options.expect.encode('ascii')
    assert expected in (run/'received.html').read_bytes()
    assert expected in (run/'document.txt').read_bytes()
    if options.hotplug:
        import re
        assert re.findall(r'completed route (\d)', (run/'guest.log').read_text()) == ['0','1','0']
    if options.fullscreen:
        import re
        assert re.findall(r'view-test \d view (\d) zoom (\d)', (run/'guest.log').read_text()) == [
            ('1','0'), ('1','1'), ('1','1'), ('1','1'), ('1','0'), ('0','0')]
        assert re.findall(r'view-test \d view \d zoom \d menu (\d)', (run/'guest.log').read_text()) == ['0','0','1','0','0','0']
        layout=re.findall(r'layout-test \d rows (\d+) large-flags (\w+) large-icon (\w+) clock-height (\d+) dock-height (\d+)', (run/'guest.log').read_text())
        assert len(layout)==6,layout
        assert [row[0] for row in layout]==['37','20','20','20','37','30'],layout
        assert [row[1] for row in layout]==['28','22','28','22','28','0'],layout
        assert all(row[2]=='2c' for i,row in enumerate(layout) if i in (0,1,3,4)),layout
        assert [row[3:] for row in layout]==[('1','1'),('1','1'),('30','35'),('1','1'),('1','1'),('30','35')],layout
        assert re.findall(r'normal-menu \d state (\d)',(run/'guest.log').read_text())==['1','0']
        assert (run/'full-after-minute.png').exists()
        assert (run/'restored-after-minute.png').exists()
        assert 'restored-after-minute view 0' in (run/'guest.log').read_text()
    from PIL import Image
    for raw in run.glob('*.bgrx'):
        im=Image.frombytes('RGB',(640,200),raw.read_bytes(),'raw','BGRX')
        im.transpose(Image.Transpose.ROTATE_270).save(raw.with_suffix('.lcd.png'))
    if options.fullscreen:
        # The local home page is short: this is empty paper below its text.
        # Fullscreen must not retain the old BGI02 side rules or stippled margins.
        full=Image.open(run/'view-1.lcd.png').convert('RGB')
        assert full.crop((0,300,200,520)).getcolors(maxcolors=1)==[(44000,full.getpixel((100,350)))],'Fullscreen retained margins or border pixels'
        normal=Image.open(run/'view-6.lcd.png').convert('RGB')
        paper=normal.getpixel((100,350))
        for y in (48,479):
            edge=normal.crop((10,y,190,y+1)).getcolors(maxcolors=1)
            assert edge is not None and edge[0][1]!=paper,f'Normal panel end cap missing at y={y}'
    print('PASS: native guest dial -> modem -> HTTP -> 8086 renderer -> NAV page', flush=True)
finally:
    switch.terminate()
    switch.wait(timeout=10)
