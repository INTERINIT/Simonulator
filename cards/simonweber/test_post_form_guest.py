"""Local-only native-keyboard POST -> 303 GET -> safe Refresh regression.

The fixture contains one empty message field. MAME taps the stock PCE keyboard
to type the fake value "a"; no memory injection, real accounts, or public
posting is used. The switch executable is explicit so an unshipped candidate
can be tested without replacing or restarting any production process.
"""
from pathlib import Path
import argparse
import http.server
import json
import os
import shutil
import subprocess
import threading
import time
from urllib.parse import parse_qs, urlsplit

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
QUERY = 'groupId=1&groupType=1'


def wait_owned_listener(process, port):
    """A GUI bind failure may leave the process alive; verify the listener PID."""
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        assert process.poll() is None, 'Private switch exited before listening'
        listener = subprocess.run([
            'powershell', '-NoProfile', '-Command',
            f'(Get-NetTCPConnection -LocalPort {port} -State Listen -ErrorAction SilentlyContinue).OwningProcess',
        ], capture_output=True, text=True, timeout=8, creationflags=subprocess.CREATE_NO_WINDOW)
        owners = set(listener.stdout.split())
        if owners:
            assert owners == {str(process.pid)}, f'Test port {port} is not owned by private switch'
            return
        time.sleep(0.2)
    raise TimeoutError('Private switch did not open its test port')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--switch', type=Path, required=True)
    parser.add_argument('--port', type=int, default=5682)
    parser.add_argument('--stress', action='store_true', help='Long local page, links/fields and repeated native redraw/editor cycles')
    parser.add_argument('--refresh-only', action='store_true', help='Only load/refresh the long page; sample CGA bank balance every five frames')
    parser.add_argument('--refresh-count', type=int, default=3)
    parser.add_argument('--refresh-full', action='store_true', help='Switch to Full after the second normal-mode load')
    parser.add_argument('--assert-no-stripes', action='store_true', help='Fail if the refresh monitor finds opposing CGA banks')
    parser.add_argument('--payload', type=Path, help='Use an existing raw app payload, without rebuilding or modifying it')
    options = parser.parse_args()
    if not 1 <= options.port <= 65535:
        parser.error('--port must be between 1 and 65535')
    if not 1 <= options.refresh_count <= 10:
        parser.error('--refresh-count must be between 1 and 10')
    if options.refresh_only:
        options.stress = True
    switch_path = options.switch.resolve()
    if not switch_path.is_file():
        parser.error('--switch must name an existing candidate executable')
    run = ROOT / 'work/analysis' / ('weber-post-form-' + time.strftime('%Y%m%d-%H%M%S') + f'-{os.getpid()}')
    run.mkdir(parents=True)
    requests = []
    errors = []
    posted = []
    room_query = QUERY + ('&trace=' + 'pinyin-liaotian-jilu-' * 7 if options.stress else '')
    expected_body = b'message=a' + (b'&note1=fake-one&note2=fake-two&note3=fake-three' if options.stress else b'')

    def form_html(value):
        fields = (
            b'<form method="POST" action="/send?groupId=1&amp;groupType=1">'
            b'<input type="text" name="message" value="' + value + b'">'
        )
        if options.stress:
            fields += (b'<input name="note1" value="fake-one"><input name="note2" value="fake-two">'
                       b'<input name="note3" value="fake-three">')
        return fields + b'<input type="submit" value="Send"></form>'

    def page_html(is_posted):
        heading = b'<h1>Fake message posted</h1><p>message: a</p>' if is_posted else b'<h1>Local POST room</h1>'
        if not options.stress:
            return heading + (b'<p>Local fixture only.</p>' if is_posted else form_html(b''))
        result = heading + form_html(b'a' if is_posted else b'')
        target = ('/room?' + room_query).replace('&', '&amp;').encode('ascii')
        for number in range(8):
            caption = (f'lianjie{number + 1} ' + 'ni hao simon wang ye wen ben chang lian jie ' * 3).encode('ascii')
            result += b'<p><a href="' + target + b'">' + caption + b'</a></p>'
        paragraph = b'<p>liao tian ji lu: ni hao shi jie, jin tian zai Simon shang ce shi wang ye. ' + b'pin yin wen zi ' * 7 + b'</p>'
        while len(result) + len(paragraph) <= 7600:
            result += paragraph
        assert 6500 <= len(result) <= 7600
        return result

    class Origin(http.server.BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def html(self, body, status=200):
            self.send_response(status)
            self.send_header('Content-Type', 'text/html; charset=utf-8')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            requests.append({'method': 'GET', 'target': self.path})
            if self.path == '/room?' + room_query:
                self.html(page_html(False))
            elif self.path == '/posted?' + room_query and posted == ['a']:
                self.html(page_html(True))
            else:
                errors.append('Unexpected GET target or missing POST: ' + self.path)
                self.html(b'<h1>Fixture rejected unexpected GET</h1>', 400)

        def do_POST(self):
            # This server and its logs contain only generated test data.
            length = int(self.headers.get('Content-Length', '0'))
            if not 0 <= length <= 1024:
                errors.append('Invalid POST body size')
                self.html(b'<h1>Fixture rejected POST size</h1>', 400)
                return
            body = self.rfile.read(length)
            content_type = self.headers.get('Content-Type', '').split(';', 1)[0].strip().lower()
            requests.append({
                'method': 'POST', 'target': self.path,
                'content_type': content_type, 'body': body.decode('ascii', errors='replace'),
            })
            target = urlsplit(self.path)
            valid = (
                target.path == '/send' and target.query == QUERY
                and parse_qs(target.query) == {'groupId': ['1'], 'groupType': ['1']}
                and content_type == 'application/x-www-form-urlencoded'
                and body == expected_body and not posted
            )
            if not valid:
                errors.append('POST method/target/query/encoding/body/count mismatch')
                self.html(b'<h1>Fixture rejected POST</h1>', 400)
                return
            posted.append('a')
            self.send_response(303)
            self.send_header('Location', '/posted?' + room_query)
            self.send_header('Content-Length', '0')
            self.end_headers()

    origin = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Origin)
    threading.Thread(target=origin.serve_forever, daemon=True).start()
    switch = None
    print(run, flush=True)
    try:
        payload = run / 'weber_main.bin'
        card = run / 'card.bin'
        if options.payload is None:
            subprocess.run([
                str(ROOT / 'msys64/usr/bin/nasm.exe'), '-f', 'bin', '-I', str(HERE) + os.sep,
                str(HERE / 'weber_main.asm'), '-o', str(payload),
            ], check=True, cwd=run)
        else:
            assert options.payload.is_file(), 'Missing comparison payload'
            shutil.copyfile(options.payload, payload)
        subprocess.run([
            str(ROOT / 'msys64/ucrt64/bin/python.exe'), str(HERE / 'make_card.py'),
            '--payload', str(payload), '--output', str(card), '--files', str(run / 'card-files'),
            '--url', f'http://127.0.0.1:{origin.server_port}/room?{room_query}',
        ], check=True, cwd=run)
        for name in ('cfg', 'nvram'):
            (run / name).mkdir()
        switch = subprocess.Popen(
            [str(switch_path), '--port', str(options.port)],
            cwd=run, creationflags=subprocess.CREATE_NO_WINDOW,
        )
        wait_owned_listener(switch, options.port)
        command = [
            str(ROOT / 'mame/ibmsimon.exe'), 'ibmsimon', '-rompath', str(ROOT / 'roms'),
            '-skip_gameinfo', '-noui_active', '-video', 'none', '-sound', 'none', '-throttle',
            '-bitb', f'socket.127.0.0.1:{options.port}', '-pcmcia', 'melcard_1800k', '-sram', str(card),
            '-cfg_directory', str(run / 'cfg'), '-nvram_directory', str(run / 'nvram'),
            '-autoboot_script', str(HERE / 'test_post_form_guest.lua'),
        ]
        with (run / 'process.log').open('wb') as output:
            process = subprocess.run(
                command, cwd=run, env=dict(os.environ, WEBER_POST_RUN=run.as_posix(), WEBER_POST_STRESS=str(int(options.stress)),
                    WEBER_REFRESH_ONLY=str(int(options.refresh_only)), WEBER_REFRESH_COUNT=str(options.refresh_count),
                    WEBER_REFRESH_FULL=str(int(options.refresh_full)), WEBER_NO_STRIPES=str(int(options.assert_no_stripes))),
                stdout=output, stderr=subprocess.STDOUT, timeout=900 if options.stress else 500,
                creationflags=subprocess.CREATE_NO_WINDOW,
            )
        print((run / 'guest.log').read_text(), flush=True)
        result = (run / 'result.txt').read_text()
        print(result, flush=True)
        assert process.returncode == 0, f'MAME exited with {process.returncode}'
        assert result.startswith('PASS '), result
        assert not errors, errors
        assert posted == ([] if options.refresh_only else ['a']), posted
        expected_requests = [
            ('GET', '/room?' + room_query),
            ('POST', '/send?' + QUERY),
            ('GET', '/posted?' + room_query),
            ('GET', '/posted?' + room_query),
        ]
        if options.refresh_only:
            expected_requests = [('GET', '/room?' + room_query)] * options.refresh_count
        elif options.stress:
            expected_requests += [('GET', '/posted?' + room_query)] * 3
        assert [(r['method'], r['target']) for r in requests] == expected_requests, requests
    finally:
        if switch is not None and switch.poll() is None:
            switch.terminate()
            try:
                switch.wait(timeout=10)
            except subprocess.TimeoutExpired:
                switch.kill()
                switch.wait(timeout=10)
        origin.shutdown()
        origin.server_close()
        # All values are generated locally; useful even on a failed assertion.
        (run / 'origin-requests.json').write_text(json.dumps({'requests': requests, 'errors': errors}, indent=2))


if __name__ == '__main__':
    main()
