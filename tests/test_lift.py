"""The recompiler: whole programs, damaged files, and the JNI layer. Single instructions: tests/lift/check_instructions.py"""
import json
import shutil
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path

from helpers import FIXTURES, ROOT

from kalagas import KalagasError
from kalagas.web import lift

SPIN = FIXTURES / "spin.apk"
RT = ROOT / "kalagas" / "templates" / "lift"
HERE = ROOT / "tests" / "lift"


def sh(*cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if r.returncode:
        raise AssertionError(f"{cmd[0]} failed:\n{r.stdout[-2000:]}{r.stderr[-4000:]}")
    return r.stdout


@unittest.skipUnless(shutil.which("cargo"), "needs Rust")
class Lift(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.tmp = Path(t.name)

    def so(self):
        with zipfile.ZipFile(SPIN) as z:
            return z.read("lib/arm64-v8a/libspin.so")

    def test_scan(self):
        r, = lift.scan(SPIN, log=lambda m: None)
        self.assertEqual((r["library"], r["covered"], r["functions"], r["imports_missing"]), ("libspin.so", 1.0, r["functions_complete"], []))
        self.assertIn("100.00%", lift.render_scan([r]))

    def test_port_is_generated(self):
        r = lift.lift(SPIN, self.tmp / "web", log=lambda m: None)
        hooks = (self.tmp / "web/src/hooks.c").read_text()
        self.assertIn("onDrawFrame(env, 0, (jfloat)seconds)", hooks)
        self.assertEqual(r["covered"], 1.0)
        with self.assertRaises(KalagasError):
            lift.lift(SPIN, self.tmp / "x", lib="nope.so", log=lambda m: None)

    def test_damaged_libraries_are_refused_not_crashed(self):
        exe, so = lift.lifter(lambda m: None), bytearray(self.so())
        for i in range(0, len(so), 211):
            bad = bytearray(so)
            bad[i:i + 4] = b"\xff\xff\xff\x7f"
            (self.tmp / "a.so").write_bytes(bad)
            r = subprocess.run([exe, "scan", self.tmp / "a.so"], capture_output=True, text=True, timeout=60)
            self.assertIn(r.returncode, (0, 2), f"offset {i}: {r.stderr}")
        (self.tmp / "a.so").write_bytes(so[:700])
        self.assertEqual(subprocess.run([exe, "scan", self.tmp / "a.so"], capture_output=True).returncode, 2)

    @unittest.skipUnless(shutil.which("clang") and shutil.which("ld.lld") and Path("/usr/aarch64-linux-gnu/include").is_dir(),
                         "needs clang, lld and libc6-dev-arm64-cross")
    def test_programs_behave_the_same(self):
        exe = lift.lifter(lambda m: None)
        both = [HERE / "program.c", HERE / "program_main.c"]
        sh("clang", "-O1", "-w", "-ffp-contract=off", *both, "-lm", "-o", self.tmp / "native")
        want = sh(self.tmp / "native")
        for level in ("-O0", "-O2", "-O3", "-Oz"):
            with self.subTest(level=level):
                sh("clang", "--target=aarch64-linux-gnu", "-isystem", "/usr/aarch64-linux-gnu/include", "-w", level, "-ffp-contract=off",
                   "-fPIC", "-shared", "-nostdlib", "-fuse-ld=lld", "-Wl,--unresolved-symbols=ignore-all", both[0], "-o", self.tmp / "p.so")
                out = self.tmp / f"lifted{level}"
                r = json.loads(sh(exe, "lift", self.tmp / "p.so", out))
                self.assertEqual((r["unsupported"], r["imports_missing"]), (0, []))
                sh("clang", "-O1", "-w", "-DLIFTED", f"-I{RT}", f"-I{out}", *out.glob("*.c"), RT / "kl_rt.c", RT / "kl_libc.c", both[1], "-lm", "-o", out / "run")
                self.assertEqual(sh(out / "run", out / "image.bin"), want)

    @unittest.skipUnless(shutil.which("emcc") and shutil.which("node"), "needs Emscripten and Node.js")
    def test_jni_both_ways(self):
        """Mixed arguments into the library, strings out, and a Java call from inside it."""
        web = self.tmp / "web"
        lift.lift(SPIN, web, log=lambda m: None)
        (web / "test.c").write_text("""
#include <jni.h>
#include <stdio.h>
#include <string.h>
#include "hooks.h"
jint JNI_OnLoad(JavaVM *, void *);
jstring Java_com_kalagas_spin_MainActivity_blend(JNIEnv *, jclass, jint, jfloat, jlong, jdouble, jstring);
int main(void) {
    JNIEnv *env = kalagas_jni_env();
    JNI_OnLoad(kalagas_jni_vm(), 0);
    jstring s = Java_com_kalagas_spin_MainActivity_blend(env, 0, -7, 1.5f, -9000000000LL, 2.25, (*env)->NewStringUTF(env, "ok"));
    const char *t = (*env)->GetStringUTFChars(env, s, 0);
    puts(strcmp(t, "-7 1.50 -9000000000 2.250 ok") ? t : "BLEND OK");
    puts(kalagas_jni_native("com/kalagas/spin/MainActivity", "onSurfaceCreated", "()V") ? "REGISTERED" : "not registered");
    return 0;
}
""")
        src = [web / "test.c", web / "src/jni_lifted.c", web / "src/kalagas_jni.c", web / "src/android_shim.c",
               *(web / "lifted").glob("*.c"), *(web / "runtime").glob("*.c")]
        sh("emcc", "-O1", "-w", "-DKALAGAS_WEB=1", *[f"-I{web / d}" for d in ("include", "src", "runtime", "lifted")], *src, "-sFULL_ES2=1", "-sMAX_WEBGL_VERSION=2",
           "-sALLOW_MEMORY_GROWTH=1", "-sEXIT_RUNTIME=1", "-sEXPORTED_FUNCTIONS=_main,_malloc,_free",
           "-sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToUTF8,lengthBytesUTF8", "--embed-file", f"{web / 'lifted/image.bin'}@/lifted/image.bin", "-o", web / "t.js")
        out = sh("node", "--no-experimental-fetch", web / "t.js")
        self.assertIn("BLEND OK", out)
        self.assertIn("REGISTERED", out)


if __name__ == "__main__":
    unittest.main()
