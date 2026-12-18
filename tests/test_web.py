import json
import shutil
import subprocess
import tempfile
import threading
import unittest
import urllib.request
from pathlib import Path

from helpers import HELLO, ROOT, make_apk

from kalagas import KalagasError
from kalagas.web import jni, scaffold, site, symbols

TEMPLATES = ROOT / "kalagas" / "templates"


class Web(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.tmp = Path(t.name)

    def html5(self, page="<html><head><title>g</title><script src='cordova.js'></script></head><body><script src='game.js'></script></body></html>"):
        app = make_apk(self.tmp / "g.apk", {"assets/www/index.html": page, "assets/www/game.js": "1",
                                            "assets/www/img/a.png": "x", "assets/other.txt": "no"})
        return scaffold.scaffold(app, self.tmp / "web"), self.tmp / "web"

    def test_symbols(self):
        r = symbols.analyse(HELLO)
        status = {s: g["status"] for lib in r["libraries"] for g in lib["groups"] for s in g["symbols"]}
        self.assertEqual(status, {"__android_log_print": "shim", "glClear": "ok", "glMatrixMode": "work", "malloc": "ok",
                                  "pthread_create": "work", "slCreateEngine": "work", "vkCreateInstance": "blocked"})
        for s, want in {"sleep": "C library", "slCreateEngine": "OpenSL ES audio", "alGenBuffers": "OpenAL", "alarm": "C library",
                        "glColorMask": "GLES 2 and 3", "glColor4f": "GLES 1 fixed pipeline", "glScalef": "GLES 1 fixed pipeline",
                        "glScissor": "GLES 2 and 3", "connect": "Sockets", "alloca": "C library"}.items():
            self.assertEqual(symbols.classify(s)[0], want, s)

    def test_jni(self):
        m = {x["symbol"]: x for x in jni.analyse(HELLO)}
        self.assertEqual(m["Java_com_kalagas_hello_MainActivity_draw_1frame"]["library"], "libhello.so")
        self.assertEqual(m["Java_com_kalagas_hello_MainActivity_add__II"]["library"], "libhello.so")
        self.assertIsNone(m["Java_com_kalagas_hello_MainActivity_add___3ILjava_lang_String_2"]["library"])

    def test_html5_scaffold(self):
        r, web = self.html5()
        page = (web / "index.html").read_text()
        self.assertEqual(r["route"], "html5")
        self.assertIn("cordova-stub.js'", page)
        self.assertLess(page.index("kalagas-runtime.js"), page.index("game.js"))
        self.assertTrue((web / "img/a.png").is_file())
        self.assertFalse((web / "other.txt").exists())
        self.assertEqual(site.audit(web)["problems"], [])

    def test_every_route_renders(self):
        for route in scaffold.ROUTES:
            if route != "html5":
                out = self.tmp / route
                scaffold.scaffold(HELLO, out, route)
                self.assertTrue((out / "PORTING.md").is_file())
                for p in out.rglob("*"):
                    if p.is_file():
                        self.assertNotIn("{{", p.read_text("utf-8"), p)

    def test_audit_finds_real_problems(self):
        (self.tmp / "index.html").write_text('<script src="/a.js"></script><script src="B.js"></script>'
                                             '<img src="http://x.test/a.png"><link href="none.css">')
        (self.tmp / "b.js").write_text("new SharedArrayBuffer(1)")
        r = site.audit(self.tmp)
        text = " ".join(p["problem"] for p in r["problems"])
        for want in ("starts with /", "spelled b.js", "not https", "none.css does not exist", "viewport", "threads"):
            self.assertIn(want, text)
        self.assertFalse(r["ok"])

    def test_split(self):
        _, web = self.html5()
        big = bytes(range(256)) * 10000
        (web / "game.data").write_bytes(big)
        self.assertEqual(site.split(web, 1), ["game.data"])
        entry = json.loads((web / "kalagas-chunks.json").read_text())["files"]["game.data"]
        self.assertEqual(b"".join((web / p).read_bytes() for p in entry["parts"]), big)
        self.assertIn("chunks: true", (web / "index.html").read_text())
        with self.assertRaises(KalagasError):
            site.split(self.tmp, 1)

    def test_server_headers(self):
        _, web = self.html5()
        (web / "a.wasm").write_bytes(b"\0asm")
        srv = site.server(web, 0)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        self.addCleanup(srv.server_close)
        self.addCleanup(srv.shutdown)
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        h = opener.open(f"http://127.0.0.1:{srv.server_address[1]}/a.wasm").headers
        self.assertEqual((h["Content-Type"], h["Cross-Origin-Embedder-Policy"]), ("application/wasm", "require-corp"))


@unittest.skipUnless(shutil.which("emcc") and shutil.which("node"), "needs Emscripten and Node.js")
class Native(unittest.TestCase):
    def test_jni_bridge(self):
        """Compile the bridge with AddressSanitizer and run it in Node."""
        n, w = TEMPLATES / "native", ROOT / "tests" / "web"
        with tempfile.TemporaryDirectory() as tmp:
            t = Path(tmp)
            (t / "assets/data").mkdir(parents=True)
            (t / "assets/data/hello.txt").write_bytes(b"hello")
            objs = []
            for src in (n / "src/kalagas_jni.c", n / "src/android_shim.c", w / "jni_c_side.c", w / "jni_test.cpp"):
                objs.append(src.name + ".o")
                subprocess.run([shutil.which("em++" if src.suffix == ".cpp" else "emcc"), f"-I{n / 'include'}", "-fsanitize=address",
                                "-c", src, "-o", objs[-1]], cwd=t, check=True)
            subprocess.run([shutil.which("em++"), "-fsanitize=address", *objs, "-o", "t.js", "--pre-js", w / "jni_java.js",
                            "--embed-file", "assets@/assets", "-sALLOW_MEMORY_GROWTH=1", "-sINITIAL_MEMORY=128MB", "-sEXIT_RUNTIME=1",
                            "-sEXPORTED_FUNCTIONS=_main,_malloc,_free",
                            "-sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToUTF8,lengthBytesUTF8"], cwd=t, check=True)
            # Emscripten 3.1.6 mistakes Node's own fetch for a browser's.
            r = subprocess.run(["node", "--no-experimental-fetch", "t.js"], cwd=t, capture_output=True, text=True)
            self.assertIn("JNI TEST OK", r.stdout, r.stdout + r.stderr)

    def test_scaffold_builds(self):
        with tempfile.TemporaryDirectory() as tmp:
            web = Path(tmp) / "web"
            scaffold.scaffold(HELLO, web, "native")
            for cmd in (["emcmake", "cmake", "-B", "build"], ["cmake", "--build", "build"]):
                r = subprocess.run(cmd, cwd=web, capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertEqual(site.audit(web / "site")["problems"], [])


if __name__ == "__main__":
    unittest.main()
