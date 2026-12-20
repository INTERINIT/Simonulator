"""Type into empty native PCE fields using an isolated, fake-account card.

Run with Python 3 on the project's Windows MAME build. NASM and the card
builder use the same bundled tools as build_card.ps1. The test starts its own
AMPS switch (port 5678 by default) and local HTTP fixture; it never submits an
account or modifies the normal SimonWeber card. Only screenshots are captured.
"""
from pathlib import Path
import argparse
import http.server
import os
import subprocess
import threading
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--switch', type=Path, default=ROOT / 'amps-switch/Simon_AMPS_Switch.exe')
    parser.add_argument('--port', type=int, default=5678)
    options = parser.parse_args()
    if not 1 <= options.port <= 65535:
        parser.error('--port must be between 1 and 65535')
    run = ROOT / 'work/analysis' / ('weber-empty-form-' + time.strftime('%Y%m%d-%H%M%S') + f'-{os.getpid()}')
    run.mkdir(parents=True)
    requests = []

    class Origin(http.server.BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            requests.append(self.path)
            body = (
                b'<h1>Empty field fixture</h1><form action="/unused" method="GET">'
                b'<input name="account"><input type="password" name="password">'
                b'<input type="submit" value="Login"></form>'
            )
            self.send_response(200)
            self.send_header('Content-Type', 'text/html; charset=utf-8')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    origin = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Origin)
    threading.Thread(target=origin.serve_forever, daemon=True).start()
    switch = None
    print(run, flush=True)
    try:
        payload = run / 'weber_main.bin'
        card = run / 'card.bin'
        # Keep all generated code/files local to this run, not CARD_FILES or
        # weber_main.bin alongside the project's source.
        subprocess.run([
            str(ROOT / 'msys64/usr/bin/nasm.exe'), '-f', 'bin', '-I', str(HERE) + os.sep,
            str(HERE / 'weber_main.asm'), '-o', str(payload),
        ], check=True, cwd=run)
        subprocess.run([
            str(ROOT / 'msys64/ucrt64/bin/python.exe'), str(HERE / 'make_card.py'),
            '--payload', str(payload), '--output', str(card), '--files', str(run / 'card-files'),
            '--url', f'http://127.0.0.1:{origin.server_port}/login',
        ], check=True, cwd=run)
        for name in ('cfg', 'nvram'):
            (run / name).mkdir()
        switch = subprocess.Popen(
            [str(options.switch.resolve()), '--port', str(options.port)],
            cwd=run, creationflags=subprocess.CREATE_NO_WINDOW,
        )
        command = [
            str(ROOT / 'mame/ibmsimon.exe'), 'ibmsimon', '-rompath', str(ROOT / 'roms'),
            '-skip_gameinfo', '-noui_active', '-video', 'none', '-sound', 'none', '-throttle',
            '-bitb', f'socket.127.0.0.1:{options.port}', '-pcmcia', 'melcard_1800k', '-sram', str(card),
            '-cfg_directory', str(run / 'cfg'), '-nvram_directory', str(run / 'nvram'),
            '-autoboot_script', str(HERE / 'test_empty_form_guest.lua'),
        ]
        with (run / 'process.log').open('wb') as output:
            process = subprocess.run(
                command, cwd=run, env=dict(os.environ, WEBER_EMPTY_RUN=run.as_posix()),
                stdout=output, stderr=subprocess.STDOUT, timeout=400,
                creationflags=subprocess.CREATE_NO_WINDOW,
            )
        print((run / 'guest.log').read_text(), flush=True)
        result = (run / 'result.txt').read_text()
        print(result, flush=True)
        assert process.returncode == 0, f'MAME exited with {process.returncode}'
        assert result.startswith('PASS '), result
        assert requests == ['/login'], f'Editing unexpectedly fetched/submitted: {requests}'
    finally:
        if switch is not None:
            switch.terminate()
            switch.wait(timeout=10)
        origin.shutdown()
        origin.server_close()


if __name__ == '__main__':
    main()
