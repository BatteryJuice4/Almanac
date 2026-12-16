#!/usr/bin/env python3
"""make_books.py — writes the Reader's test books next to this script (tests/ui/epub.txt,
tests/unit/test_book.c). Original text, made up for the tests. Run it again after changing
it; the output is byte-for-byte the same each time (fixed dates, fixed order).

  The Clockmaker.epub   EPUB 2: NCX contents, two chapters in one file (fragments),
                        entities, a list, a rule, a cover page with only a picture, and a
                        long chapter (over 32 KB, so the inflater's window wraps)
  Small Hours.epub      EPUB 3: nav contents only, files in subfolders ("../" links,
                        "%20" in a name), chapter titles that are not headings
  Locked.epub           its text "encrypted" (random bytes) with META-INF/encryption.xml:
                        the Reader must say it is protected
  Field Notes.html      a plain HTML page: chapters from its headings
"""
import os
import random
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
DATE = (2026, 12, 5, 10, 30, 0)

CONTAINER = """<?xml version="1.0" encoding="UTF-8"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
  <rootfiles>
    <rootfile full-path="{opf}" media-type="application/oebps-package+xml"/>
  </rootfiles>
</container>
"""

XHTML = """<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE html>
<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">
<head><title>{title}</title><style>p {{ text-indent: 1em; }}</style></head>
<body>
{body}
</body>
</html>
"""


def write_epub(name, opf_path, files, encrypt=None):
    """files: [(path, text)] in order after mimetype and container."""
    path = os.path.join(HERE, name)
    with zipfile.ZipFile(path, "w") as z:
        def add(n, data, method=zipfile.ZIP_DEFLATED):
            info = zipfile.ZipInfo(n, DATE)
            info.compress_type = method
            info.external_attr = 0o644 << 16
            z.writestr(info, data, compresslevel=9 if method == zipfile.ZIP_DEFLATED else None)
        add("mimetype", "application/epub+zip", zipfile.ZIP_STORED)
        add("META-INF/container.xml", CONTAINER.format(opf=opf_path))
        if encrypt:
            add("META-INF/encryption.xml", encrypt)
        for n, data in files:
            add(n, data)


def clockmaker():
    chapter3 = "\n".join(
        "<p>Tick {0}: the long hall of clocks went on, case after case, each one a little "
        "out of step with the next, and Ada wrote down what every one of them said.</p>".format(i)
        for i in range(1, 260))
    files = [
        ("OEBPS/content.opf", """<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="id">
  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
    <dc:title>The Clockmaker&apos;s Daughter</dc:title>
    <dc:identifier id="id">almanac-test-clockmaker</dc:identifier>
    <dc:language>en</dc:language>
  </metadata>
  <manifest>
    <item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>
    <item id="cover" href="cover.xhtml" media-type="application/xhtml+xml"/>
    <item id="c1" href="ch1.xhtml" media-type="application/xhtml+xml"/>
    <item id="c3" href="ch3.xhtml" media-type="application/xhtml+xml"/>
    <item id="img" href="cover.png" media-type="image/png"/>
  </manifest>
  <spine toc="ncx">
    <itemref idref="cover"/>
    <itemref idref="c1"/>
    <itemref idref="c3"/>
  </spine>
</package>
"""),
        ("OEBPS/toc.ncx", """<?xml version="1.0" encoding="UTF-8"?>
<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1">
  <head><meta name="dtb:uid" content="almanac-test-clockmaker"/></head>
  <docTitle><text>The Clockmaker's Daughter</text></docTitle>
  <navMap>
    <navPoint id="n1" playOrder="1">
      <navLabel><text>One: The Shop on Mill Lane</text></navLabel>
      <content src="ch1.xhtml"/>
    </navPoint>
    <navPoint id="n2" playOrder="2">
      <navLabel><text>Two: Winding Day</text></navLabel>
      <content src="ch1.xhtml#two"/>
    </navPoint>
    <navPoint id="n3" playOrder="3">
      <navLabel><text>Three: The Hall of Clocks</text></navLabel>
      <content src="ch3.xhtml"/>
    </navPoint>
  </navMap>
  <pageList><pageTarget id="p1" type="normal" value="1"><navLabel><text>1</text></navLabel>
    <content src="ch1.xhtml#p1"/></pageTarget></pageList>
</ncx>
"""),
        ("OEBPS/cover.xhtml", XHTML.format(title="Cover", body='<div><img src="cover.png" alt="Cover"/></div>')),
        ("OEBPS/ch1.xhtml", XHTML.format(title="One", body="""
<h1>One: The Shop on Mill Lane</h1>
<p>Ada&#8217;s father mended clocks &amp; watches in a narrow shop at the end of
Mill Lane. &ldquo;Every clock,&rdquo; he said, &ldquo;is a <em>promise</em> about the <b>future</b>.&rdquo;</p>
<p>The shop sold three things:</p>
<ul><li>clocks that ran fast,</li><li>clocks that ran slow,</li><li>and one that
stood still&#x2014;on purpose.</li></ul>
<hr/>
<!-- a comment with <p>markup</p> inside, never shown -->
<h2 id="two">Two: Winding Day</h2>
<p>On the first of each month every clock in the shop was wound,<br/>one by one,
from the left.</p>
<script>document.write("never shown");</script>
""")),
        ("OEBPS/ch3.xhtml", XHTML.format(title="Three", body="<h1>Three: The Hall of Clocks</h1>\n" + chapter3)),
        ("OEBPS/cover.png", bytes(range(256)) * 4),
    ]
    write_epub("The Clockmaker.epub", "OEBPS/content.opf", files)


def small_hours():
    files = [
        ("EPUB/package.opf", """<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="uid">
  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
    <dc:identifier id="uid">almanac-test-small-hours</dc:identifier>
    <dc:title>Small Hours</dc:title>
    <dc:language>en</dc:language>
  </metadata>
  <manifest>
    <item id="nav" href="nav/toc.xhtml" media-type="application/xhtml+xml" properties="nav"/>
    <item id="a" href="text/part%20one.xhtml" media-type="application/xhtml+xml"/>
    <item id="b" href="text/part2.xhtml" media-type="application/xhtml+xml"/>
  </manifest>
  <spine>
    <itemref idref="a"/>
    <itemref idref="b"/>
  </spine>
</package>
"""),
        ("EPUB/nav/toc.xhtml", XHTML.format(title="Contents", body="""
<nav epub:type="landmarks"><ol><li><a href="../text/part2.xhtml">Not a chapter</a></li></ol></nav>
<nav epub:type="toc" id="toc"><h1>Contents</h1>
<ol>
  <li><a href="../text/part%20one.xhtml"><span>Midnight</span></a></li>
  <li><a href="../text/part2.xhtml#dawn">Before Dawn</a></li>
</ol></nav>""")),
        ("EPUB/text/part one.xhtml", XHTML.format(title="Midnight", body="""
<p class="title">Midnight</p>
<p>The town slept. Only the baker was up, and the cat, and Tomas, who could not sleep
because tomorrow he would leave.</p>""")),
        ("EPUB/text/part2.xhtml", XHTML.format(title="Before Dawn", body="""
<p>He packed by candlelight.</p>
<div id="dawn"><p class="title">Before Dawn</p>
<p>At five the sky went grey, then pale, then the colour of milk.</p></div>
<pre>  a list:
    bread
    a map</pre>""")),
    ]
    write_epub("Small Hours.epub", "EPUB/package.opf", files)


def locked():
    rnd = random.Random(42)
    blob = bytes(rnd.randrange(256) for _ in range(3000))
    enc = """<?xml version="1.0" encoding="UTF-8"?>
<encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
  <EncryptedData xmlns="http://www.w3.org/2001/04/xmlenc#">
    <CipherData><CipherReference URI="OPS/text.xhtml"/></CipherData>
  </EncryptedData>
</encryption>
"""
    files = [
        ("OPS/book.opf", """<?xml version="1.0"?>
<package xmlns="http://www.idpf.org/2007/opf" version="2.0">
  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Locked</dc:title></metadata>
  <manifest><item id="t" href="text.xhtml" media-type="application/xhtml+xml"/></manifest>
  <spine><itemref idref="t"/></spine>
</package>
"""),
    ]
    path = os.path.join(HERE, "Locked.epub")
    write_epub("Locked.epub", "OPS/book.opf", files, encrypt=enc)
    # the "encrypted" text: random bytes stored as if deflated
    with zipfile.ZipFile(path, "a") as z:
        info = zipfile.ZipInfo("OPS/text.xhtml", DATE)
        info.compress_type = zipfile.ZIP_STORED
        info.external_attr = 0o644 << 16
        z.writestr(info, blob)
    # mark that entry as deflated (method 8) in both headers, as DRM'd books are
    data = bytearray(open(path, "rb").read())
    name = b"OPS/text.xhtml"
    i = data.find(b"PK\x03\x04")
    while i >= 0:
        if data[i + 30:i + 30 + len(name)] == name:
            data[i + 8:i + 10] = b"\x08\x00"
        i = data.find(b"PK\x03\x04", i + 4)
    i = data.find(b"PK\x01\x02")
    while i >= 0:
        if data[i + 46:i + 46 + len(name)] == name:
            data[i + 10:i + 12] = b"\x08\x00"
        i = data.find(b"PK\x01\x02", i + 4)
    open(path, "wb").write(bytes(data))


def field_notes():
    html = """<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>Field Notes</title></head>
<body>
<h1>Field Notes</h1>
<p>Notes from a week of walking the coast path, kept in a pocket book.</p>
<h2>Monday</h2>
<p>Rain until noon. Saw three herons &mdash; or the same heron three times.</p>
<h2>Tuesday</h2>
<table><tr><td>Miles</td><td>11</td></tr><tr><td>Blisters</td><td>2</td></tr></table>
<p>Caf&eacute; at the harbour closed. Ate bread on the wall.</p>
</body></html>
"""
    with open(os.path.join(HERE, "Field Notes.html"), "w", newline="\n") as f:
        f.write(html)


if __name__ == "__main__":
    clockmaker()
    small_hours()
    locked()
    field_notes()
