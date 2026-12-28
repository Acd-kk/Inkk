"""Check the actual OOXML package with an independent ZIP and XML reader."""
import os
from pathlib import Path
import posixpath
import subprocess
import sys
import tempfile
from xml.etree import ElementTree as ET
import zipfile

NS = {
    "r": "http://schemas.openxmlformats.org/officeDocument/2006/relationships",
    "a": "http://schemas.openxmlformats.org/drawingml/2006/main",
    "asvg": "http://schemas.microsoft.com/office/drawing/2016/SVG/main",
    "m": "http://schemas.openxmlformats.org/officeDocument/2006/math",
    "w": "http://schemas.openxmlformats.org/wordprocessingml/2006/main",
}


def check(path):
    with zipfile.ZipFile(path) as doc:
        assert doc.testzip() is None, "ZIP CRC check failed"
        names = doc.namelist()
        assert len(names) == len(set(names)), "Duplicated part name"
        parts = {p: ET.fromstring(doc.read(p)) for p in names if p.endswith((".xml", ".rels"))}
        root = parts["word/document.xml"]
        for tag in ["w:tbl", "w:bookmarkStart", "w:hyperlink", "m:f", "m:rad", "m:sSup"]:
            assert root.find(".//" + tag, NS) is not None, tag
        assert len(root.findall(".//m:oMath", NS)) >= 2
        rels = parts["word/_rels/document.xml.rels"]
        targets = {}
        for entry in rels:
            key = entry.attrib["Id"]
            assert key not in targets
            if entry.get("TargetMode") != "External":
                target = posixpath.normpath("word/" + entry.attrib["Target"])
                assert target in names, target
                targets[key] = target
        embed = "{" + NS["r"] + "}embed"
        diagrams = root.findall(".//a:blip", NS)
        assert diagrams, "No diagram drawing"
        for drawing in diagrams:
            bitmap = targets[drawing.attrib[embed]]
            svg_ref = drawing.find(".//asvg:svgBlip", NS)
            assert svg_ref is not None, "Drawing is missing its vector source"
            vector = targets[svg_ref.attrib[embed]]
            assert vector.endswith(".svg") and bitmap.endswith(".png")
            assert doc.read(bitmap).startswith(b"\x89PNG\r\n\x1a\n")
            assert ET.fromstring(doc.read(vector)).tag == "{http://www.w3.org/2000/svg}svg"
        types = {item.get("Extension"): item.get("ContentType") for item in parts["[Content_Types].xml"]}
        assert types["png"] == "image/png" and types["svg"] == "image/svg+xml"
        print(f"Verified {len(names)} package parts and {len(diagrams)} SVG/PNG pairs")


if __name__ == "__main__":
    sample = Path(sys.argv[1]).resolve()
    if sample.suffix.lower() == ".docx":
        check(sample)
    else:
        with tempfile.TemporaryDirectory(prefix="inkk-docx-") as root:
            env = dict(os.environ, INKK_EXPORT_SAMPLES="1", INKK_PROFILE=root)
            subprocess.run([str(sample), "generate:docx"], env=env, cwd=root, check=True, timeout=45)
            check(Path(root) / "published" / "article.docx")
