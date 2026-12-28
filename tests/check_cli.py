"""Exercise the actual executable, including a staged Linux or macOS install."""

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile
from xml.etree import ElementTree


def check(executable, work):
    env = dict(os.environ, INKK_PROFILE=str(work / "settings"))
    source = work / "文稿 #1.md"
    original = "# Portable 文稿\n\nLocal **Markdown** and $x^2$.\n".encode()
    source.write_bytes(original)

    def export(destination, *extra, expected=0):
        result = subprocess.run(
            [executable, "--lang", "en", "--export", source, destination, *extra],
            cwd=work, env=env, capture_output=True, timeout=40,
        )
        if result.returncode != expected:
            raise RuntimeError(f"{destination.name}: exit {result.returncode}, "
                               f"expected {expected}\n{result.stderr.decode(errors='replace')}")

    html = work / "预览 file.html"
    html.write_bytes(b"keep")
    export(html, expected=3)
    assert html.read_bytes() == b"keep"
    export(source, "--overwrite", expected=3)
    export(html, "--overwrite")
    page = html.read_text(encoding="utf-8")
    assert "Portable" in page and "文稿" in page
    assert 'class="inline"' in page and 'src="data:image/' in page
    pdf = work / "export.pdf"
    export(pdf)
    assert pdf.read_bytes().startswith(b"%PDF-")
    png = work / "export.png"
    export(png)
    header = png.read_bytes()[:24]
    assert header.startswith(b"\x89PNG\r\n\x1a\n")
    assert min(struct.unpack(">II", header[16:24])) > 0
    word = work / "export.docx"
    export(word)
    with zipfile.ZipFile(word) as document:
        body = ElementTree.fromstring(document.read("word/document.xml"))
        assert "Portable 文稿" in "".join(body.itertext())
    assert source.read_bytes() == original


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Inkk CLI ") as temp:
        check(Path(sys.argv[1]).resolve(strict=True), Path(temp))
