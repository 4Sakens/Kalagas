import json
import shutil
import tempfile
import unittest
import zipfile
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

from helpers import FIXTURES, HELLO, make_apk, metadata

from kalagas import KalagasError, package, rebuild, strings, tools, unity
from kalagas.identify import engines, identify, plan, render, render_plan


class Tmp(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.tmp = Path(t.name)


class Identify(Tmp):
    def check(self, files, engine, **details):
        info = identify(make_apk(self.tmp / "a.apk", files))
        self.assertEqual(info["engine"]["id"], engine)
        for k, v in details.items():
            self.assertEqual(info["engine"].get(k), v)
        self.assertTrue(render(info) and render_plan(plan(info, "a.apk")))
        return info

    def test_real_apk(self):
        info = identify(HELLO)
        app = info["app"]
        self.assertEqual((app["package"], app["version_name"], app["version_code"]), ("com.kalagas.hello", "1.2.3", 7))
        self.assertEqual((app["min_sdk"], app["target_sdk"], app["gles"]), (24, 35, "2.0"))
        self.assertEqual(app["launcher"], "com.kalagas.hello.MainActivity")
        self.assertEqual(app["permissions"], ["android.permission.VIBRATE"])
        self.assertIs(app["extract_native_libs"], False)
        self.assertEqual(info["native"]["arm64-v8a"][0]["page_align"], 16384)
        self.assertEqual(info["engine"]["id"], "native")

    def test_unity_il2cpp(self):
        meta = "assets/bin/Data/Managed/Metadata/global-metadata.dat"
        files = {"lib/arm64-v8a/libil2cpp.so": b"x", meta: metadata(31),
                 "assets/bin/Data/globalgamemanagers": b"\0" * 20 + b"2022.3.10f1\0"}
        self.check(files, "unity-il2cpp", unity_version="2022.3.10f1", il2cpp_metadata_version=31)
        info = self.check({**files, meta: metadata(magic=1)}, "unity-il2cpp")
        self.assertTrue(info["protection"])

    def test_engines(self):
        self.check({"assets/bin/Data/Managed/Assembly-CSharp.dll": b"MZ"}, "unity-mono")
        self.check({"lib/arm64-v8a/libgodot_android.so": b""}, "godot")
        self.check({"assets/www/index.html": b"<html>"}, "capacitor")
        self.check({"assets/www/index.html": b"<html>", "assets/www/cordova.js": b"", "assets/www/js/rpg_core.js": b""}, "rpgmaker")
        self.check({"assets/index.android.bundle": bytes.fromhex("c61fbc03c103191f") + (96).to_bytes(4, "little")},
                   "react-native", bundle="Hermes bytecode v96")
        self.check({"res/x.txt": b""}, "java")

    def test_bundle_is_merged(self):
        base = make_apk(self.tmp / "base.apk", {"classes.dex": b"bad"})
        split = make_apk(self.tmp / "split.apk", {"lib/arm64-v8a/libgodot_android.so": b""})
        with zipfile.ZipFile(self.tmp / "g.xapk", "w") as z:
            z.write(base, "base.apk")
            z.write(split, "config.arm64_v8a.apk")
            z.writestr("Android/obb/main.1.obb", b"")
        info = identify(self.tmp / "g.xapk")
        self.assertEqual((info["format"], info["engine"]["id"]), ("xapk", "godot"))
        self.assertIn("OBB", " ".join(info["warnings"]))

    def test_bad_input(self):
        (self.tmp / "x.apk").write_bytes(b"nope")
        with self.assertRaises(KalagasError):
            identify(self.tmp / "x.apk")
        with self.assertRaises(KalagasError):
            identify(self.tmp / "missing.apk")

    def test_damaged_libraries_do_not_crash(self):
        with zipfile.ZipFile(HELLO) as z:
            so = z.read("lib/arm64-v8a/libhello.so")
        for cut in range(0, len(so), 97):
            identify(make_apk(self.tmp / "a.apk", {"lib/arm64-v8a/a.so": so[:cut]}))


class Safety(Tmp):
    def test_paths_cannot_escape(self):
        for bad in ("../x", "/etc/x", "a/../../x", "..\\x", "C:/x", ""):
            with self.assertRaises(KalagasError, msg=bad):
                package.safe_join(self.tmp, bad)
        self.assertEqual(package.safe_join(self.tmp, "a/b"), (self.tmp / "a" / "b").resolve())

    def test_force_only_deletes_own_folders(self):
        mine = package.clean_dir(self.tmp / "mine")
        (mine / "f").write_text("x")
        with self.assertRaises(KalagasError):
            package.clean_dir(mine)
        package.clean_dir(mine, force=True)
        self.assertFalse((mine / "f").exists())
        theirs = self.tmp / "theirs"
        theirs.mkdir()
        (theirs / "f").write_text("x")
        with self.assertRaises(KalagasError):
            package.clean_dir(theirs, force=True)
        self.assertTrue((theirs / "f").exists())


class Registry(Tmp):
    def test_data(self):
        ids = [t["id"] for t in tools.registry()]
        self.assertEqual(len(ids), len(set(ids)))
        for t in tools.registry():
            self.assertTrue(t["license"] and t["use"] and t["repo"].startswith("https://github.com/"), t["id"])
            for url in t.get("urls", {}).values():
                self.assertTrue(url.startswith(t["repo"] + "/releases/download/"), url)
        for e in engines():
            self.assertIn(e["web"]["effort"], range(1, 6))
            for step in e["steps"] + e["web"]["steps"]:
                if step.startswith("kalagas tools install"):
                    self.assertLessEqual(set(step.split()[3:]), set(ids))

    def install(self, payload):
        with mock.patch.dict("os.environ", KALAGAS_HOME=str(self.tmp)), \
                mock.patch("urllib.request.urlopen", return_value=open(payload, "rb")):
            return tools.install("apktool", log=lambda m: None)

    def test_changed_download_is_refused(self):
        a, b = self.tmp / "a", self.tmp / "b"
        a.write_bytes(b"first")
        b.write_bytes(b"second")
        self.assertIn("installed", self.install(a))
        shutil.rmtree(self.tmp / "tools")
        with self.assertRaisesRegex(KalagasError, "changed"):
            self.install(b)
        self.assertFalse(list((self.tmp / "tools").rglob("*.jar")))


class Strings(Tmp):
    def setUp(self):
        super().setUp()
        self.app = self.tmp / "app"
        shutil.copytree(FIXTURES / "hello", self.app)
        self.file = self.tmp / "es.json"
        strings.export(self.app, self.file, "es")

    def fill(self, **changes):
        good = {"string/app_name": "Hola Kalagas", "string/greeting": "%1$s, tienes %2$d monedas",
                "string/rich": "Toca <b>Jugar</b> para empezar\\n¡Suerte!", "string/dont": "L'ami & \"yo\"".replace("&", "&amp;"),
                "plurals/lives/one": "%d vida", "plurals/lives/other": "%d vidas",
                "string-array/levels/0": "Playa"}
        good.update(changes)
        data = json.loads(self.file.read_text("utf-8"))
        for r in data["strings"]:
            r["target"] = good.get(r["key"], "")
        self.file.write_text(json.dumps(data), "utf-8")

    def test_round_trip(self):
        keys = [r["key"] for r in json.loads(self.file.read_text("utf-8"))["strings"]]
        self.assertNotIn("string/abc_action_bar_up", keys)
        self.fill()
        self.assertEqual([p["level"] for p in strings.check(self.file, self.app)], ["missing"])
        strings.apply(self.file, self.app)
        out = (self.app / "res/values-es/strings.xml").read_text("utf-8")
        self.assertIn("Toca <b>Jugar</b>", out)
        self.assertIn(r"L\'ami &amp; \"yo\"", out)
        arrays = (self.app / "res/values-es/arrays.xml").read_text("utf-8")
        self.assertLess(arrays.index("Playa"), arrays.index("Volcano"))
        strings.export(self.app, self.file, "es")
        self.assertIn("Hola Kalagas", self.file.read_text("utf-8"))

    def test_broken_translations_are_stopped(self):
        for key, bad in {"string/greeting": "Hola", "string/rich": "Toca Jugar\\nya", "string/app_name": "A & B"}.items():
            self.fill(**{key: bad})
            with self.assertRaises(KalagasError, msg=bad):
                strings.apply(self.file, self.app)
        self.assertFalse((self.app / "res/values-es").exists())

    def test_android_quoting(self):
        for raw, plain in {'"Don\'t"': "Don't", r"Don\'t": "Don't", 'Tap <b>Play</b>"\n\nGo  now!"': r"Tap <b>Play</b>\n\nGo  now!",
                           "a\n   b": "a b", r"\@home": "@home", r"\u00e9": "é", r"C:\\x \n y": r"C:\\x \n y"}.items():
            self.assertEqual(strings.decode(raw), plain)
            self.assertEqual(strings.decode(strings.encode(plain)), plain)
        self.assertEqual(strings.encode(" a  b "), r"\u0020a \u0020b\u0020")

    def test_language_codes(self):
        for given, want in {"es": "es", "pt-BR": "pt-rBR", "zh-Hans": "b+zh+Hans", "pt-rBR": "pt-rBR"}.items():
            self.assertEqual(strings.qualifier(given), want)
        with self.assertRaises(KalagasError):
            strings.qualifier("../x")


class Align(Tmp):
    def test_align(self):
        src = self.tmp / "in.apk"
        with zipfile.ZipFile(src, "w") as z:
            for i in range(9):
                z.writestr("n" * (i + 1), b"x" * i)
            z.writestr("lib/arm64-v8a/a.so", b"so" * 999)
            z.writestr("res/ñ.arsc", b"abc")
            z.writestr("c.txt", b"c" * 99, zipfile.ZIP_DEFLATED)
        self.assertTrue(rebuild.alignment_problems(src))
        rebuild.align(src, self.tmp / "out.apk")
        self.assertEqual(rebuild.alignment_problems(self.tmp / "out.apk"), [])
        with zipfile.ZipFile(src) as a, zipfile.ZipFile(self.tmp / "out.apk") as b:
            self.assertIsNone(b.testzip())
            self.assertEqual({n: a.read(n) for n in a.namelist()}, {n: b.read(n) for n in b.namelist()})


class FakeText:
    def __init__(self, obj, text):
        self.obj, self.m_Name, self.m_Script = obj, "menu", text

    def save(self):
        self.obj.text = self.m_Script


class FakeObject:
    def __init__(self, text):
        self.type, self.path_id, self.text = SimpleNamespace(name="TextAsset"), 5, text
        self.assets_file = SimpleNamespace(name="level0")

    def read(self):
        return FakeText(self, self.text)


class Unity(Tmp):
    """Our own logic only. UnityPy itself is replaced, so these do not prove real files work."""

    def test_text_round_trip(self):
        src, rows, dest = self.tmp / "a.ab", self.tmp / "t.json", self.tmp / "b.ab"
        src.write_bytes(b"x")
        obj = FakeObject("Play")
        env = SimpleNamespace(objects=[obj, FakeObject("\0bin")], file=SimpleNamespace(save=lambda: obj.text.encode()))
        with mock.patch("kalagas.unity._unitypy", return_value=SimpleNamespace(load=lambda p: env)):
            self.assertEqual(unity.text_export(src, rows), 1)
            data = json.loads(rows.read_text("utf-8"))
            data["texts"][0]["target"] = "Jugar"
            rows.write_text(json.dumps(data), "utf-8")
            with self.assertRaises(KalagasError):
                unity.text_apply(src, rows, src)
            env.objects.pop()
            self.assertEqual(unity.text_apply(src, rows, dest), 1)
            self.assertEqual(dest.read_bytes(), b"Jugar")
            env.objects.clear()
            with self.assertRaisesRegex(KalagasError, "no Unity objects"):
                unity.text_export(src, rows)


if __name__ == "__main__":
    unittest.main()
