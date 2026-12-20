"""Opt-in FarEastOnline login using only real Simon pen/keyboard input.

Credentials are read from one JSON stdin line, then passed in child environment
variables (not command arguments). Never run this as an unattended CI test.
The test does not send chat messages. No screenshots or memory dumps are made;
the entire private guest/card/NVRAM directory is removed on exit.
"""
from pathlib import Path
import json
import http.server
import os
import re
import subprocess
import sys
import tempfile
import threading
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PRIVATE_RUN = None


def stop_owned(process):
    if process is None or process.poll() is not None: return
    process.terminate()
    try:
        process.wait(timeout=10)
    except subprocess.TimeoutExpired:
        process.kill(); process.wait(timeout=10)


def main():
    global PRIVATE_RUN
    credentials = json.loads(sys.stdin.readline())
    account, password = credentials['account'], credentials['password']
    nickname = credentials['nickname']
    assert account.isascii() and account.isdigit() and len(account) <= 95
    assert password and len(password) <= 95 and all(c in 'abcdefghijklmnopqrstuvwxyz0123456789' for c in password)
    fixture = os.environ.get('WEBER_LIVE_FIXTURE') == '1'
    origin = None
    initial_url = 'https://ydzx.panretro.com/user/login'
    if fixture:
        from urllib.parse import parse_qs, urlsplit
        assert (account, password, nickname) == ('1234567890', 'test12345', 'DEMO')
        class Origin(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_): pass
            def do_GET(self):
                request = urlsplit(self.path)
                if request.path == '/login':
                    body = b'<form action="/authenticate"><input name="account"><input name="password" type="password"><input type="submit"></form>'
                elif request.path == '/authenticate':
                    correct = parse_qs(request.query) == {'account': ['1234567890'], 'password': ['test12345']}
                    body = (b'<h1>DEMO</h1><a href="/user/setting/index">DEMO</a>' if correct else b'Invalid fake credentials')
                elif request.path == '/user/setting/index':
                    body = b'<a href="/user/setting/operate/changeLang/EN">English</a>'
                elif request.path == '/user/setting/operate/changeLang/EN':
                    body = b'<h1>English</h1><p>Local fixture only</p>'
                else: body = b'Unexpected fixture request'
                self.send_response(200); self.send_header('Content-Type', 'text/html; charset=utf-8')
                self.send_header('Content-Length', str(len(body))); self.end_headers(); self.wfile.write(body)
        origin = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Origin)
        threading.Thread(target=origin.serve_forever, daemon=True).start()
        initial_url = f'http://127.0.0.1:{origin.server_port}/login'
    temporary_root = (ROOT / 'work/analysis').resolve()
    with tempfile.TemporaryDirectory(prefix='weber-private-login-', dir=temporary_root) as directory:
        run = Path(directory).resolve()
        assert run.parent == temporary_root
        PRIVATE_RUN = run
        payload, card = run / 'browser.bin', run / 'card.bin'
        listing = run / 'browser.lst'
        subprocess.run([str(ROOT / 'msys64/usr/bin/nasm.exe'), '-f', 'bin', '-I', str(HERE) + os.sep,
                        str(HERE / 'weber_main.asm'), '-o', str(payload), '-l', str(listing)], check=True, stdout=subprocess.DEVNULL)
        symbols = {}
        for line in listing.read_text().splitlines():
            match = re.match(r'\s*\d+\s+([0-9A-F]{8})\s+.*?\b(wf_fields|link_count|link_urls)\s+(?:db|times)\b', line)
            if match: symbols[match[2]] = str(int(match[1], 16))
        assert len(symbols) == 3
        subprocess.run([str(ROOT / 'msys64/ucrt64/bin/python.exe'), str(HERE / 'make_card.py'),
                        '--payload', str(payload), '--output', str(card), '--files', str(run / 'card-files'),
                        '--url', initial_url], check=True, stdout=subprocess.DEVNULL)
        for folder in ('cfg', 'nvram'): (run / folder).mkdir()
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
        switch_path = os.environ.get('WEBER_LIVE_SWITCH', str(ROOT / 'amps-switch/Simon_AMPS_Switch.exe'))
        switch = subprocess.Popen([switch_path, '--port', '5680'],
                                  cwd=run, startupinfo=startup, creationflags=subprocess.CREATE_NO_WINDOW,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.5)
        process = None
        try:
            # A GUI process may survive a bind failure. Check the actual
            # listener PID, not just TCP connectivity or process liveness.
            listener = subprocess.run(['powershell', '-NoProfile', '-Command',
                '(Get-NetTCPConnection -LocalPort 5680 -State Listen -ErrorAction Stop).OwningProcess'],
                check=True, capture_output=True, text=True, creationflags=subprocess.CREATE_NO_WINDOW)
            assert set(listener.stdout.split()) == {str(switch.pid)}, 'Test port is not owned by private switch'
            environment = dict(os.environ, WEBER_LIVE_RUN=run.as_posix(), WEBER_LIVE_ACCOUNT=account,
                               WEBER_LIVE_PASSWORD=password, WEBER_LIVE_NICKNAME=nickname,
                               WEBER_LIVE_KEYS=(HERE / 'test_pce_keys.lua').as_posix(),
                               WEBER_LIVE_FIELDS=symbols['wf_fields'], WEBER_LIVE_LINKS=symbols['link_urls'],
                               WEBER_LIVE_LINK_COUNT=symbols['link_count'])
            command = [str(ROOT / 'mame/ibmsimon.exe'), 'ibmsimon', '-rompath', str(ROOT / 'roms'),
                       '-skip_gameinfo', '-noui_active', '-video', 'none', '-sound', 'none', '-throttle',
                       '-bitb', 'socket.127.0.0.1:5680', '-pcmcia', 'melcard_1800k', '-sram', str(card),
                       '-cfg_directory', str(run / 'cfg'), '-nvram_directory', str(run / 'nvram'),
                       '-autoboot_script', str(HERE / 'test_live_login.lua')]
            process = subprocess.Popen(command, cwd=run, env=environment, startupinfo=startup,
                                       creationflags=subprocess.CREATE_NO_WINDOW,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            environment.clear(); credentials.clear(); account = password = ''
            started, last = time.monotonic(), ''
            while process.poll() is None:
                if time.monotonic() - started > 650:
                    raise TimeoutError('Live guest deadline exceeded')
                state = (run / 'status.txt').read_text() if (run / 'status.txt').exists() else 'boot'
                if state != last:
                    # Lua writes fixed phase names only, never fields or URLs.
                    print('Guest phase: ' + state, flush=True); last = state
                time.sleep(1)
            result_path = run / 'result.txt'
            result = result_path.read_text() if result_path.exists() else 'FAIL guest ended without result'
            print(result, flush=True)
            assert process.returncode == 0 and result.startswith('PASS'), 'Live guest validation failed'
        finally:
            try:
                stop_owned(process)
            finally:
                try:
                    stop_owned(switch)
                finally:
                    if origin is not None: origin.shutdown(); origin.server_close()
    PRIVATE_RUN = None
    print('Private test card, NVRAM and temporary editing files removed', flush=True)


if __name__ == '__main__':
    try:
        main()
    except Exception as error:
        # Never dump exceptions with request URLs or credentials.
        print('FAIL ' + type(error).__name__, flush=True)
        if PRIVATE_RUN is not None and PRIVATE_RUN.exists():
            print('Private test cleanup incomplete; protect/remove this directory: ' + str(PRIVATE_RUN), flush=True)
        raise SystemExit(1)
