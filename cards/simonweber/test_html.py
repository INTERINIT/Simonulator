"""Execute the assembled 16-bit parser against bounded, hostile HTML inputs."""
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "work/tools/weber-test-deps"))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16
from unicorn.x86_const import (
    UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS,
    UC_X86_REG_SP, UC_X86_REG_AX,
)

WRAPPER = """bits 16
cpu 8086
org 0
jmp short start
dw html_buffer, html_length, document_text, document_length, link_count, link_urls
dw text_columns, page_lines, page_entry, weber_page, next_page_offset
dw test_plain, page_before, page_after, test_done
dw text_pixel_limit, text_width_table, test_widths
dw link_text_start, link_text_end, active_link
start:
cmp byte [test_plain], 0
jne .plain
call weber_parse_html
jmp .done
.plain:
call weber_parse_text
.done:
mov byte [test_done], 1
hlt
page_entry:
call weber_make_page
mov byte [test_done], 1
hlt
%include "weber_html.inc"
html_length dw 0
html_buffer times 8193 db 0
test_plain db 0
test_done db 0
test_widths times 95 db 1
page_before times 16 db 0a5h
weber_page times 2048 db 0cch
page_after times 16 db 05ah
"""


def assemble():
    with tempfile.TemporaryDirectory(prefix="weber-parser-") as temp:
        source = Path(temp) / "test.asm"
        output = Path(temp) / "test.bin"
        source.write_text(WRAPPER, encoding="ascii")
        subprocess.run([str(ROOT / "msys64/usr/bin/nasm.exe"), "-f", "bin", "-I", str(HERE) + "/", str(source), "-o", str(output)], check=True)
        binary = output.read_bytes()
    return binary


class Document:
    def __init__(self, binary, html, *, columns=24, lines=22, plain=False,
                 pixel_limit=0, widths=None):
        self.offsets = struct.unpack_from("<21H", binary, 2)
        offsets = self.offsets
        assert len(html) <= 8192
        self.vm = vm = Uc(UC_ARCH_X86, UC_MODE_16)
        vm.mem_map(0, 0x100000)
        self.base = base = 0x20000
        self.binary = binary
        self.columns = columns
        self.lines = lines
        self.pixel_limit = pixel_limit
        self.widths = widths
        vm.mem_write(base, binary)
        vm.mem_write(base+offsets[0], html)
        vm.mem_write(base+offsets[1], struct.pack("<H", len(html)))
        vm.mem_write(base+offsets[6], bytes([columns]))
        vm.mem_write(base+offsets[7], bytes([lines]))
        vm.mem_write(base+offsets[11], bytes([plain]))
        vm.mem_write(base+offsets[15], struct.pack('<H', pixel_limit))
        if widths is not None:
            assert len(widths) == 95
            vm.mem_write(base+offsets[16], struct.pack('<H', offsets[17]))
            vm.mem_write(base+offsets[17], bytes(widths))
        for reg in (UC_X86_REG_CS, UC_X86_REG_DS):
            vm.reg_write(reg, base//16)
        vm.reg_write(UC_X86_REG_ES, 0x4000)
        vm.reg_write(UC_X86_REG_SS, 0x3000)
        vm.reg_write(UC_X86_REG_SP, 0xfffe)
        vm.emu_start(base, base+len(binary), count=3000000)
        assert vm.mem_read(base+offsets[14], 1)[0] == 1, "Parser instruction budget exhausted"
        assert vm.reg_read(UC_X86_REG_ES) == 0x4000, "Parser did not restore ES"
        assert vm.reg_read(UC_X86_REG_SP) == 0xfffe, "Parser stack imbalance"
        length = struct.unpack("<H", vm.mem_read(base+offsets[3], 2))[0]
        assert length < 8192
        self.text = bytes(vm.mem_read(base+offsets[2], length)).decode("ascii")
        assert vm.mem_read(base+offsets[2]+length, 1)[0] == 0, "Document lacks NUL terminator"
        count = vm.mem_read(base+offsets[4], 1)[0]
        assert count <= 8
        self.links = [bytes(vm.mem_read(base+offsets[5]+i*256, 256)).split(b"\0")[0].decode("ascii") for i in range(count)]
        starts = struct.unpack('<8H', vm.mem_read(base+offsets[18], 16))
        ends = struct.unpack('<8H', vm.mem_read(base+offsets[19], 16))
        self.link_ranges = list(zip(starts[:count], ends[:count]))
        for start, end in self.link_ranges:
            assert 0 <= start <= end <= length, ('Invalid link range', start, end, length)
            if end:
                assert start < end
                assert not self.text[start].isspace() and not self.text[end-1].isspace()
                assert '[1]' not in self.text[start:end], 'Link hit range includes its numbered marker'
        assert not any(starts[count:]) and not any(ends[count:]), 'Ranges escaped retained link count'
        assert vm.mem_read(base+offsets[20], 1)[0] == 255, 'EOF left an active anchor'
        if pixel_limit and widths is not None:
            assert all(sum(max(1, widths[ord(c)-32]) for c in line) <= pixel_limit
                       for line in self.text.splitlines()), (pixel_limit, self.text[:200])
        else:
            assert all(len(line) <= columns for line in self.text.splitlines()), (columns, self.text[:160])

    def page(self, offset):
        vm, base, offsets = self.vm, self.base, self.offsets
        vm.mem_write(base+offsets[14], b"\0")
        vm.mem_write(base+offsets[9], b"\xcc" * 2048)
        vm.reg_write(UC_X86_REG_AX, offset)
        vm.emu_start(base+offsets[8], base+len(self.binary), count=300000)
        assert vm.mem_read(base+offsets[14], 1)[0] == 1, "Pagination did not return"
        assert vm.reg_read(UC_X86_REG_ES) == 0x4000, "Pagination did not restore ES"
        assert vm.reg_read(UC_X86_REG_SP) == 0xfffe, "Pagination stack imbalance"
        assert bytes(vm.mem_read(base+offsets[12], 16)) == b"\xa5" * 16, "Page underrun"
        assert bytes(vm.mem_read(base+offsets[13], 16)) == b"\x5a" * 16, "Page overrun"
        output = bytes(vm.mem_read(base+offsets[9], 2048))
        assert b"\0" in output, "Viewport has no bounded terminator"
        page = output.split(b"\0", 1)[0].decode("ascii")
        following = struct.unpack("<H", vm.mem_read(base+offsets[10], 2))[0]
        assert len(page.splitlines()) <= self.lines, (self.lines, page)
        assert page == self.text[offset:offset+len(page)], "Viewport dropped or changed document bytes"
        if following:
            assert following == offset + len(page), "Next offset skipped/repeated text"
            assert offset < following < len(self.text), "Next offset escaped document or failed to advance"
        else:
            assert offset + len(page) == len(self.text), "End marker discarded unrendered text"
        return page, following

    def all_pages(self):
        offset, pages = 0, []
        while True:
            page, following = self.page(offset)
            pages.append(page)
            if not following:
                break
            offset = following
            assert len(pages) < 1024, "Pagination failed to terminate"
        assert "".join(pages) == self.text, "Full-page reconstruction lost bytes"
        return pages


def native_widths(font):
    """Use the measured metadata shipped to the real guest UI, not a mock font."""
    source = (HERE/'weber_ui.inc').read_text(encoding='utf-8')
    match = re.search(rf'^web_font{font}_widths:\s*\n((?:\s+db [^\n]+\n)+)', source, re.M)
    assert match, f'Native font {font} advance table not found'
    values = [int(n) for row in match.group(1).splitlines()
              for n in row.strip().removeprefix('db ').split(',')]
    assert len(values) == 95
    return values


def reference_wrap(text, widths, limit):
    """Independent greedy whole-word layout, including oversized-word splitting."""
    rows = []
    measure = lambda value: sum(max(1, widths[ord(c)-32]) for c in value)
    for paragraph in text.split('\n'):
        current = ''
        for word in paragraph.split():
            if current and measure(current+' '+word) > limit:
                rows.append(current)
                current = ''
            while measure(word) > limit:
                cut = 1
                while cut < len(word) and measure(word[:cut+1]) <= limit:
                    cut += 1
                rows.append(word[:cut])
                word = word[cut:]
            if word:
                current += (' ' if current else '') + word
        rows.append(current)
    return '\n'.join(rows)


def main():
    binary = assemble()
    def parse(html):
        document = Document(binary, html)
        return document.text, document.links

    text, links = parse(b'<html><head><title>hidden</title><style>x{display:none}</style></head><body><h1>SimonWeber</h1><p>Hello &amp; welcome.</p><a href="/About?q=A+B">Read more</a><script>hidden()</script></body></html>')
    assert "SimonWeber" in text and "Hello & welcome." in text
    assert "hidden" not in text and links == ["/About?q=A+B"], (text, links)
    assert "[1] Read more" in text
    assert parse(b'<strong>Visible</strong><header>Heading</header><p>Body</p>')[0].replace('\n','') == 'VisibleHeadingBody'
    assert parse(b'&lt;&gt;&quot;&apos;&nbsp;&#65;&#x42;')[0] == '<>"\' AB'
    assert parse(b'abc &broken text')[0] == 'abc &broken text'
    for body in (b'a'*8192, b'<'*8192, b'&'*8192, b'<a href="'+b'x'*8000, b'<script>'+b'>'+b'a'*7000):
        parse(body)
    text, links = parse(b' '.join(b'<a href="/%d">link</a>'%i for i in range(20)))
    assert len(links) == 8
    assert all(len(line) <= 24 for line in text.splitlines())
    print('PASS: actual 8086 HTML parser, entities, case-sensitive URLs, script/style suppression, limits, malformed input')

    # Raw-text '<' is not a generic tag opener. In the former parser it
    # swallowed the real </script>, hiding server-rendered body text until
    # a later script near the footer. No JavaScript execution is required
    # to render that intervening text correctly.
    visible = b'<p>FAKE_MESSAGE</p><a href=/real>Visible link</a>'
    raw_inputs = (
        b'<script>if (1 < 2) {}</script>',
        b'<script>var x="<!--";</script>',
        b'<script>var x="<a href=/fake>Fake</a><style>fake</style>";</script>',
        b'<ScRiPt>if (a < b) {}</sCrIpT>',
        b'<script>one <script>two</script>',
        b'<style>.x::before{content:"< <!-- <title>hidden</title>"}</style>',
        b'<textarea>ignored <script>ignored</script> <!-- </textarea>',
        b'<title>ignored <a href=/fake>Fake</a> <!-- </title>',
        b'<head><script>if (a < b) {} <!-- </head></script></head>',
    )
    for raw in raw_inputs:
        document = Document(binary, b'<p>TOP</p>'+raw+visible+b'<script>0</script>', columns=40)
        assert document.text == 'TOP\nFAKE_MESSAGE\n[1] Visible link', (raw, document.text)
        assert document.links == ['/real'], (raw, document.links)
        document.all_pages()
    # Prefixes, controls, and incomplete terminators must never release the
    # suppressed region or create fake clickable links. Exact end-tag names
    # may be followed by HTML whitespace, '/', or '>' (not arbitrary controls).
    for kind in (b'script', b'style', b'textarea', b'title'):
        for suffix in (b'x>', b'-bad>', b'0>', b'\x01>', b'\x00>', b'\x0b>', b'\xff>'):
            raw = b'<'+kind+b'>ignored</'+kind+suffix+b'<a href=/fake>Fake</a></'+kind+b'>'
            document = Document(binary, raw+visible, columns=40)
            assert 'Fake' not in document.text and document.links == ['/real'], (kind, suffix, document.text)
            assert 'FAKE_MESSAGE' in document.text
        for whitespace in (b' ', b'\t', b'\n', b'\f', b'\r', b'/'):
            document = Document(binary, b'<'+kind+b'>ignored</'+kind.upper()+whitespace+b'>'+visible, columns=40)
            assert 'FAKE_MESSAGE' in document.text and document.links == ['/real'], (kind, whitespace)
        for tail in (b'<', b'</', b'</'+kind[:-1], b'</'+kind):
            document = Document(binary, b'<p>TOP</p><'+kind+b'>ignored'+tail)
            assert document.text == 'TOP\n' and document.links == [], (kind, tail, document.text)
    for raw in (b'<script>'+b'<'*8000, b'<style>'+b'<!--'*1900,
                b'<textarea>'+b'</textareaX>'*600):
        document = Document(binary, raw)
        assert not document.text and not document.links
    print('PASS: raw-text comparisons/comments/fake tags, exact case-insensitive terminators, boundaries and truncated inputs')

    # Hit ranges refer to the final wrapped document, not source HTML offsets
    # or the numbered marker. End offsets are exclusive and trailing spaces
    # are excluded; UI can intersect them with any exact pagination window.
    document = Document(binary, b'prefix <a href="/one">  first <strong>bold</strong> &amp; last  </a> suffix '
                        b'<a href="/two">second</a>', columns=28)
    assert document.links == ['/one', '/two']
    labels = [' '.join(document.text[a:b].split()) for a, b in document.link_ranges]
    assert labels == ['first bold & last', 'second'], (document.text, document.link_ranges)
    assert 'suffix' not in document.text[slice(*document.link_ranges[0])]
    document = Document(binary, b'<a href=/empty></a><a href=/spaces> \n\t </a>'
                        b'<a href=/script><script>not visible</script></a>'
                        b'<a name=plain>No href</a><a href=/open>Unclosed tail', columns=28)
    assert document.link_ranges[:3] == [(0, 0)] * 3
    assert document.text[slice(*document.link_ranges[3])] == 'Unclosed tail'
    document = Document(binary, b'<a href=/first>One<a name=nohref>Not linked</a>'
                        b'<a href=/second>Two<a href=/third>Three</a> outside', columns=28)
    assert [''.join(document.text[a:b].split()) for a, b in document.link_ranges] == ['One', 'Two', 'Three']
    document = Document(binary, b'<a title="href=javascript:evil" HREF = "/real?x=A&amp;b=B">Real</a>'
                        b'<a href="javascript:evil">JS</a><a href="mailto:x@y">Email</a>'
                        b'<a href="javascript&#58;evil">Encoded</a><a href="file:/x">File</a>'
                        b'<a href="https:/broken">Malformed</a><a href="https://">Empty host</a>'
                        b'<a href="HTTPS://example.test/path">HTTPS</a><a href=#part>Part</a>', columns=28)
    assert document.links == ['/real?x=A&amp;b=B', 'HTTPS://example.test/path', '#part'], document.links
    assert [''.join(document.text[a:b].split()) for a, b in document.link_ranges] == ['Real', 'HTTPS', 'Part']
    assert Document(binary, b'<a href="/' + b'x'*239 + b'">Too long</a>').links == []
    for inert in (b'<!-- > <a href=/fake>Fake</a> -->',
                  b'<textarea><a href=/fake>Fake</a></textarea>',
                  b'<head>hidden<script>"</head><a href=/fake>Fake</a>"</script></head>'):
        document = Document(binary, inert+b'<a href=/real>Real</a>')
        assert document.links == ['/real'] and 'Fake' not in document.text and 'hidden' not in document.text
    for font in (1, 3):
        widths = native_widths(font)
        for limit in (169, 200):
            phrase = ('a long linked phrase with several words ' * 8).strip()
            html = ('prefix <a href=/multiline>' + phrase + '</a> after <a href=/last>End</a>').encode()
            document = Document(binary, html, columns=8, lines=8, pixel_limit=limit, widths=widths)
            start, end = document.link_ranges[0]
            assert ' '.join(document.text[start:end].split()) == phrase
            assert '\n' in document.text[start:end]
            offset = 0
            recovered = ''
            for page in document.all_pages():
                begin, finish = max(offset, start), min(offset + len(page), end)
                if begin < finish:
                    recovered += page[begin-offset:finish-offset]
                offset += len(page)
            assert recovered == document.text[start:end], 'Page intersection lost clickable link text'
    document = Document(binary, b' '.join(b'<a href="/%d">word%d</a>' % (i, i) for i in range(12)), columns=12)
    assert len(document.link_ranges) == 8
    assert [''.join(document.text[a:b].split()) for a, b in document.link_ranges] == [f'word{i}' for i in range(8)]
    assert Document(binary, b'<a href=/inert>Plain</a>', plain=True).link_ranges == []
    print('PASS: exact clickable anchor ranges, markers excluded, empty/inert anchors, safe schemes, wrap/page intersections and 8-link cap')

    # Re-layout must preserve all visible text while changing wrap points.
    # Each viewport is built by the actual guest function, not Python slicing.
    words = ("alpha beta gamma Delta0123 epsilon zeta theta " * 70).strip()
    fixtures = [
        ("<p>" + words + "</p>").encode(),
        b"A" * 2100,
        b"<p>" + b"one two three four five six seven eight nine ten " * 95 + b"</p>",
        b"<p>first</p><p>second</p><strong>bold</strong><header>Header</header><p>end</p>",
        b"<p></p>",
        b"A" * 8192,
    ]
    for columns in (12, 16, 24, 28):
        for lines in (8, 16, 22, 32):
            for fixture in fixtures:
                document = Document(binary, fixture, columns=columns, lines=lines)
                pages = document.all_pages()
                assert all(len(page) <= lines * (columns + 1) for page in pages)
            document = Document(binary, fixtures[0], columns=columns, lines=lines)
            assert " ".join(document.text.split()) == words, "Word wrapping dropped/reordered visible words"
    print("PASS: 16 dynamic width/height combinations; exact Next-offset reconstruction, wrapping and page bounds")

    # Explicit newline boundaries must neither create a phantom empty last
    # viewport nor drop a final unterminated line.
    for lines in (8, 15, 16, 19, 22, 29, 32, 36):
        for count in (lines - 1, lines, lines + 1, lines * 3):
            for trailing_lf in (False, True):
                plain = "\n".join(f"line{i:03d}" for i in range(count)) + ("\n" if trailing_lf else "")
                document = Document(binary, plain.encode(), columns=12, lines=lines, plain=True)
                assert document.text == plain
                assert len(document.all_pages()) == (count + lines - 1) // lines
    print("PASS: exact viewport boundaries, last line without LF and no extra blank terminal page")

    plain_fixtures = [
        (b"A < B & C\nLiteral <strong> &amp;", "A < B & C\nLiteral <strong> &amp;"),
        (b"first\r\nsecond\n\nlast", "first\nsecond\n\nlast"),
        (b"<script>shown</script>\n<header>plain</header>\n&unknown;", "<script>shown</script>\n<header>plain</header>\n&unknown;"),
    ]
    for body, expected in plain_fixtures:
        document = Document(binary, body, columns=28, lines=16, plain=True)
        assert document.text == expected, (body, document.text, expected)
        assert document.links == []
        document.all_pages()
    print("PASS: text/plain preserves literal angle brackets/ampersands, CRLF and blank lines")

    # Pixel advances come from the same native font-1/font-3 tables used by
    # weber_ui_pixel_metrics. Character fallback is deliberately set to eight:
    # the old loose column limit must not suppress proportional-font density.
    mixed = ('iiii jjjj WWW MMMM wide Narrow 1234567890 punctuation:!? '
             'AVAVAVAVAVAVAVAVAVAVAVAVAVAVAVAVAVAVAVAV i ')
    # Keep ordinary and very long words separate for an independent model.
    pixel_samples = [
        'One two three four five six seven eight nine ten',
        'iiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiiii WWWW iii WWWW',
        'Wide '+('W'*77)+' narrow '+('i'*250)+' tail',
        'punctuation !"#$%&\'()*+,-./0123456789:;<=>?@ [\\]^_` {|}~',
        'First line\n\nLiteral <strong> &amp;\nLast line',
        (mixed * 18).rstrip(),
    ]
    for font in (1, 3):
        widths = native_widths(font)
        for limit in (169, 180, 196, 200):
            for sample in pixel_samples:
                document = Document(binary, sample.encode(), columns=8, lines=32,
                                    plain=True, pixel_limit=limit, widths=widths)
                assert document.text == reference_wrap(sample, widths, limit), (
                    font, limit, sample, document.text, reference_wrap(sample, widths, limit))
                document.all_pages()
            # These longer inputs reach the viewport byte cap before its row
            # cap. Adjacent Next offsets must still reconstruct every byte.
            for lines in (8, 15, 16, 19, 22, 29, 32, 36, 40):
                for body in (b'i'*7000, b'W'*7000, b'ii iii iiii '*570):
                    document = Document(binary, body, columns=8, lines=lines,
                                        pixel_limit=limit, widths=widths)
                    pages = document.all_pages()
                    assert all(len(page) <= 2047 for page in pages)
                    assert all(not page or page.endswith('\n') for page in pages[:-1])
            document = Document(binary, b'i'*70, columns=8, plain=True,
                                pixel_limit=limit, widths=widths)
            assert max(map(len, document.text.splitlines())) > 8
            # Exact edge equality fits; one extra glyph moves to the next row.
            # A separator at that edge must not move the preceding whole word.
            advance = widths[ord('W')-32]
            edge = advance * (limit//advance)
            word = 'W'*(limit//advance)
            for suffix in ('W', ' next', '\r\n\r\nlast'):
                sample = word+suffix
                document = Document(binary, sample.encode(), columns=8, plain=True,
                                    pixel_limit=edge, widths=widths)
                expected = reference_wrap(sample.replace('\r\n', '\n'), widths, edge)
                assert document.text == expected, (font, edge, document.text, expected)
            html = b'<p>Click <a href="/Keep?Case=A+B">this link</a> and <strong>continue</strong>.</p>'
            document = Document(binary, html, columns=8, pixel_limit=limit, widths=widths)
            assert document.links == ['/Keep?Case=A+B']
            assert '[1]' in document.text and 'continue' in document.text.replace('\n', '')
            document.all_pages()
    print('PASS: native font-1/font-3 pixel wrapping at 169/180/196/200px; whole words, long words, literals and links')
    print('PASS: 2048-byte viewport guards, complete-row pagination and exact Next reconstruction with narrow fonts')

    # A caller that has not installed either half of the new metrics API must
    # safely retain the old character layout rather than dereference offset 0.
    assert Document(binary, b'x'*50, columns=12, pixel_limit=169).text == Document(binary, b'x'*50, columns=12).text
    assert Document(binary, b'x'*50, columns=12, widths=native_widths(1)).text == Document(binary, b'x'*50, columns=12).text
    print('PASS: either-zero native metrics preserves character-count fallback')


if __name__ == '__main__':
    main()
