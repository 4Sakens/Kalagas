import struct
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
FIXTURES = ROOT / "tests" / "fixtures"
HELLO = FIXTURES / "hello.apk"


def make_apk(path, files: dict, stored=()):
    """An APK with the fixture's manifest plus the given entries."""
    with zipfile.ZipFile(HELLO) as z:
        manifest = z.read("AndroidManifest.xml")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("AndroidManifest.xml", manifest)
        for name, data in files.items():
            z.writestr(name, data, zipfile.ZIP_STORED if name in stored else zipfile.ZIP_DEFLATED)
    return path


def metadata(version=31, magic=0xFAB11BAF):
    return struct.pack("<Ii", magic, version) + bytes(64)
