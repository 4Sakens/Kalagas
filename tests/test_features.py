import io
import json
import shutil
import tempfile
import unittest
import wave
import zipfile
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

from helpers import FIXTURES, HELLO, make_apk

from kalagas import KalagasError, compare, report, unity
from kalagas.web import deploy, optimize, play, scaffold

SPIN = FIXTURES / "spin.apk"
PAGE = '<html><head><meta name="viewport" content="width=device-width"><title>t</title></head><body>{}</body></html>'


def has(module):
    import importlib.util
    return importlib.util.find_spec(module) is not None


class Case(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.tmp = Path(t.name)


class Report(Case):
    def test_report(self):
        with zipfile.ZipFile(HELLO) as z:
            dex, so = z.read("classes.dex"), z.read("lib/arm64-v8a/libhello.so")
        app = make_apk(self.tmp / "a.apk", {"classes.dex": dex, "lib/arm64-v8a/libhello.so": so, "assets/a.ogg": b"x", "assets/t.astc": b"x",
                                            "assets/bad.frag": "#version 310 es\nlayout(local_size_x=1) in;", "assets/ok.vert": "#version 300 es\nvoid main(){}"})
        r = report.analyse(app)
        self.assertEqual(sum(n for n, _ in r["reasons"]), r["score"])
        self.assertEqual(r["permissions"], [{"name": "android.permission.VIBRATE", "web": "navigator.vibrate; not on iPad"}])
        self.assertEqual([s["file"] for s in r["shaders"] if s["problems"]], ["assets/bad.frag"])
        self.assertIn(".ogg", r["audio"])
        self.assertIn("ASTC", r["textures"])
        page = report.write(r, self.tmp / "r.html").read_text("utf-8")
        self.assertIn("<table>", page)
        self.assertNotIn("**", page)
        self.assertTrue(report.write(r, self.tmp / "r.md").read_text("utf-8").startswith("# com.kalagas.hello"))
        json.loads(report.write(r, self.tmp / "r.json").read_text("utf-8"))

    def test_api_detection(self):
        types = ["Lcom/android/billingclient/api/BillingClient;", "Landroid/media/SoundPool;", "Landroid/media/SoundPoolX;"]
        with mock.patch("kalagas.report.Dex") as d:
            d.return_value.types.return_value = types
            ids = {a["id"]: a for a in report.analyse(HELLO)["android_apis"]}
        self.assertEqual(set(ids), {"billing", "sound"})
        self.assertEqual(ids["sound"]["evidence"], ["android.media.SoundPool"])

    def test_html_is_escaped(self):
        self.assertNotIn("<script>", report.to_html("# <script>alert(1)</script>\n\n- <script>\n\n| a | b |\n| --- | --- |\n| <script> | x \\| y |\n"))

    def test_compare(self):
        r = compare.compare(HELLO, SPIN)
        self.assertEqual(r["facts"]["package"], ["com.kalagas.hello", "com.kalagas.spin"])
        self.assertIn("assets/spin.vert", r["files"]["added"])
        self.assertEqual(r["permissions"]["removed"], ["android.permission.VIBRATE"])
        self.assertIn("Permissions removed: 1", compare.render(r))
        self.assertIn("No differences", compare.render(compare.compare(HELLO, HELLO)))


class Unity(Case):
    def test_inspect(self):
        def obj(i, kind, tree, file):
            o = SimpleNamespace(path_id=i, type=SimpleNamespace(name=kind), assets_file=file)
            o.read_typetree = (lambda: tree) if tree is not None else mock.Mock(side_effect=ValueError("stripped"))
            return o

        def ref(f, p):
            return {"m_FileID": f, "m_PathID": p}

        a = SimpleNamespace(name="level0", externals=[SimpleNamespace(path="sharedassets0.assets"), SimpleNamespace(path="Library/unity default resources")])
        b = SimpleNamespace(name="sharedassets0.assets", externals=[])
        env = SimpleNamespace(objects=[
            obj(1, "GameObject", {"m_Component": [{"component": ref(0, 2)}, {"component": ref(0, 99)}]}, a),
            obj(2, "MonoBehaviour", {"m_Script": ref(1, 50), "icon": ref(1, 7), "font": ref(2, 10), "none": ref(0, 0)}, a),
            obj(7, "Texture2D", {"m_TextureFormat": -5}, b), obj(8, "Mesh", None, b)])
        with mock.patch("kalagas.unity._load", return_value=env):
            r = unity.inspect("x")
        self.assertEqual([s["missing"] for s in r["missing_scripts"]], ["sharedassets0.assets:50"])
        self.assertEqual([s["missing"] for s in r["broken_references"]], ["level0:99"])
        self.assertEqual((len(r["unreadable"]), r["missing_files"]), (1, []))
        self.assertEqual(r["depends_on"]["level0"]["sharedassets0.assets"], 2)
        self.assertIn("script is missing: 1", unity.render_inspect(r))


class Build(Case):
    def test_icon_and_manifest(self):
        app = make_apk(self.tmp / "a.apk", {"assets/www/index.html": "<html><head></head></html>", "res/mipmap-hdpi/ic_launcher.png": b"1",
                                            "res/mipmap-xxhdpi/ic_launcher.png": b"123", "res/mipmap-xxhdpi/ic_launcher_foreground.png": b"123456"})
        for route in ("html5", "native"):
            out = self.tmp / route
            scaffold.scaffold(app, out, route)
            self.assertEqual((out / "kalagas-icon.png").read_bytes(), b"123")
            self.assertEqual(json.loads((out / "kalagas.webmanifest").read_text())["icons"][0]["src"], "kalagas-icon.png")
            self.assertIn("kalagas.webmanifest", (out / "index.html").read_text())

    def test_deploy(self):
        site = self.tmp / "my site"
        site.mkdir()
        with self.assertRaises(KalagasError):
            deploy.deploy(site, self.tmp)
        (site / "index.html").write_text(PAGE.format('<script src="/x.js"></script>'))
        with self.assertRaisesRegex(KalagasError, "fix these"):
            deploy.deploy(site, self.tmp)
        (site / "index.html").write_text(PAGE.format("hi"))
        self.assertEqual(len(deploy.deploy(site, self.tmp)), 2)
        text = (self.tmp / ".github/workflows/pages.yml").read_text()
        self.assertIn("path: my site", text)
        self.assertIn("${{ steps.deploy.outputs.page_url }}", text)
        (self.tmp / ".github/workflows/pages.yml").write_text("mine")
        with self.assertRaisesRegex(KalagasError, "already exists"):
            deploy.deploy(site, self.tmp)

    @unittest.skipUnless(has("PIL"), "needs Pillow")
    def test_optimize(self):
        from PIL import Image
        src, out = self.tmp / "in", self.tmp / "out"
        src.mkdir()
        Image.effect_noise((600, 400), 60).convert("RGB").save(src / "a.jpg", quality=100)
        Image.new("RGB", (300, 300), "red").save(src / "b.png", compress_level=0)
        (src / "broken.png").write_bytes(b"not a picture")
        (src / "game.js").write_text('play("boom.ogg")')
        r = optimize.optimize(src, out, quality=70, max_side=200)
        self.assertLess(r["after"], r["before"])
        with Image.open(out / "a.jpg") as small, Image.open(src / "a.jpg") as big:
            self.assertEqual((max(small.size), big.size), (200, (600, 400)))
        self.assertEqual((out / "broken.png").read_bytes(), b"not a picture")
        with self.assertRaises(KalagasError):
            optimize.optimize(src, src / "x")
        if shutil.which("ffmpeg"):
            w = io.BytesIO()
            with wave.open(w, "wb") as f:
                f.setnchannels(1)
                f.setsampwidth(2)
                f.setframerate(22050)
                f.writeframes(bytes(44100))
            (src / "t.wav").write_bytes(w.getvalue())
            if optimize._run("ffmpeg", "-y", "-i", src / "t.wav", src / "boom.ogg"):
                optimize.optimize(src, out, m4a=True, force=True)
                self.assertTrue((out / "boom.m4a").is_file())
                self.assertEqual((out / "game.js").read_text(), 'play("boom.m4a")')

    @unittest.skipUnless(has("playwright") and has("PIL") and (shutil.which("google-chrome") or shutil.which("chromium")), "needs Playwright, Pillow and a browser")
    def test_play(self):
        site = self.tmp / "site"
        site.mkdir()
        (site / "index.html").write_text(PAGE.format('<canvas id=c width=300 height=200></canvas><script>let n=0;addEventListener("mousedown",()=>n++);'
                                                     'c.getContext("2d").fillRect(9,9,90,90);new WebAssembly.Memory({initial:16})</script>'))
        steps = self.tmp / "s.json"
        steps.write_text('[{"tap": [0.5, 0.5]}, {"expect": "n === 1"}]')
        r = play.play(site, 1, steps, out=self.tmp / "r1")
        self.assertTrue(r["ok"], r)
        self.assertGreater(r["fps"], 5)
        self.assertEqual(r["wasm_bytes"], 1 << 20)
        self.assertFalse(play.play(site, 0.2, baseline=self.tmp / "r1/screen.png")["changed"])
        (site / "index.html").write_text(PAGE.format('<img src="gone.png"><script>document.body.style.background="navy";throw new Error("boom")</script>'))
        r = play.play(site, 0.2, baseline=self.tmp / "r1/screen.png", out=self.tmp / "r2")
        self.assertTrue(r["changed"])
        self.assertIn("boom", " ".join(r["errors"]))
        self.assertIn("/gone.png answered 404", r["errors"])


if __name__ == "__main__":
    unittest.main()
