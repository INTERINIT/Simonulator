"""Local fake-account form -> native PCE -> redirect -> session after redial."""
from pathlib import Path
import argparse
import http.server
import os
import shutil
import subprocess
import struct
import threading
import time
from urllib.parse import parse_qs, urlsplit

ROOT=Path(__file__).resolve().parents[2]
HERE=Path(__file__).resolve().parent


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--switch',type=Path,required=True)
    parser.add_argument('--port',type=int,default=5676)
    parser.add_argument('--inline',action='store_true')
    options=parser.parse_args()
    run=ROOT/'work/analysis'/('weber-form-guest-'+time.strftime('%Y%m%d-%H%M%S'))
    run.mkdir(parents=True)
    requests=[]

    class Origin(http.server.BaseHTTPRequestHandler):
        def log_message(self,*args): pass
        def do_GET(self):
            url=urlsplit(self.path)
            requests.append(url.path)  # never record credential query values
            if url.path=='/login':
                body=b'<h1>Local login fixture</h1><form action="/authenticate" method="GET"><input name="account" value="demo-user"><input type="password" name="password" value="fake-key"><input type="submit" value="Login"></form>'
            elif url.path=='/authenticate':
                assert parse_qs(url.query)=={'account':['demo-user'],'password':['fake-key']}
                self.send_response(302)
                self.send_header('Set-Cookie','demo_session=local-test; Path=/; HttpOnly')
                self.send_header('Location','/accepted')
                self.send_header('Content-Length','0');self.end_headers();return
            elif url.path=='/accepted' and self.headers.get('Cookie')=='demo_session=local-test':
                body=b'<h1>Session accepted</h1><a href="/private">Private page</a>'
            elif url.path=='/private' and self.headers.get('Cookie')=='demo_session=local-test':
                body=b'<h1>Private page after redial</h1><p>Offline fixture, no external account used.</p>'
            else:
                body=b'<h1>Session missing</h1>'
            self.send_response(200);self.send_header('Content-Type','text/html; charset=utf-8')
            self.send_header('Content-Length',str(len(body)));self.end_headers();self.wfile.write(body)

    origin=http.server.ThreadingHTTPServer(('127.0.0.1',0),Origin)
    threading.Thread(target=origin.serve_forever,daemon=True).start()
    card=run/'card.bin'
    subprocess.run(['powershell','-NoProfile','-File',str(HERE/'build_card.ps1'),'-OutputPath',str(card),
                    '-Url',f'http://127.0.0.1:{origin.server_port}/login'],check=True,cwd=ROOT)
    for name in ('cfg','nvram'): (run/name).mkdir()
    startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
    switch=subprocess.Popen([str(options.switch.resolve()),'--port',str(options.port)],cwd=run,
                            startupinfo=startup,creationflags=subprocess.CREATE_NO_WINDOW)
    print(run,flush=True)
    try:
        command=[str(ROOT/'mame/ibmsimon.exe'),'ibmsimon','-rompath',str(ROOT/'roms'),'-skip_gameinfo',
                 '-noui_active','-video','none','-sound','none','-throttle','-bitb',f'socket.127.0.0.1:{options.port}',
                 '-pcmcia','melcard_1800k','-sram',str(card),'-cfg_directory',str(run/'cfg'),
                 '-nvram_directory',str(run/'nvram'),'-autoboot_script',str(HERE/'test_form_guest.lua')]
        with (run/'process.log').open('wb') as output:
            process=subprocess.run(command,cwd=run,env=dict(os.environ,WEBER_FORM_RUN=run.as_posix(),WEBER_FORM_INLINE=str(int(options.inline))),
                                   stdout=output,stderr=subprocess.STDOUT,timeout=500,
                                   startupinfo=startup,creationflags=subprocess.CREATE_NO_WINDOW)
        print((run/'guest.log').read_text(),flush=True)
        from PIL import Image
        for raw in run.glob('*.bgrx'):
            Image.frombytes('RGB',(640,200),raw.read_bytes(),'raw','BGRX').transpose(Image.Transpose.ROTATE_270).save(raw.with_suffix('.lcd.png'))
        assert process.returncode==0
        result=(run/'result.txt').read_text()
        assert result.startswith('PASS'),result
        assert requests==['/login','/authenticate','/accepted','/private','/private'],requests
        data=card.read_bytes()
        sector,reserved,fats,entries,fat_sectors=(struct.unpack_from('<H',data,0x2000+11)[0],
            struct.unpack_from('<H',data,0x2000+14)[0],data[0x2000+16],
            struct.unpack_from('<H',data,0x2000+17)[0],struct.unpack_from('<H',data,0x2000+22)[0])
        directory=0x2000+(reserved+fats*fat_sectors)*sector
        names={data[directory+i*32:directory+i*32+11] for i in range(entries)}
        assert not {b'WEBSTATEBIN',b'WEBEDIT TXT',b'WEBAUTO FLG'} & names,'Temporary handoff files remain'
        print(result,flush=True)
    finally:
        switch.terminate();switch.wait(timeout=10);origin.shutdown()


if __name__=='__main__': main()
