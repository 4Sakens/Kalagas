import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from helpers import HELLO, ROOT


class Mcp(unittest.TestCase):
    def test_session(self):
        with tempfile.TemporaryDirectory() as tmp:
            shutil.copy(HELLO, tmp)
            (Path(tmp) / "a.txt").write_text("one\nfind me\n")

            def call(i, name, **args):
                return {"jsonrpc": "2.0", "id": i, "method": "tools/call", "params": {"name": name, "arguments": args}}

            msgs = [{"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18"}},
                    {"jsonrpc": "2.0", "method": "notifications/initialized"},
                    {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
                    call(3, "identify", app="hello.apk"), call(4, "identify", app="../../etc/passwd"),
                    call(5, "search", folder=".", pattern="find", glob="*.txt"), call(6, "identify"),
                    call(7, "web_scaffold", app="hello.apk", out="port"), call(8, "search", folder=".", pattern="x", glob="../*"),
                    {"jsonrpc": "2.0", "id": 9, "method": "nope"}]
            r = subprocess.run([sys.executable, "-m", "kalagas", "mcp", "--root", tmp], cwd=ROOT, capture_output=True, text=True,
                               input="\n".join(map(json.dumps, msgs)) + "\nnot json\n")
            got = [json.loads(x) for x in r.stdout.splitlines()]
            by = {g["id"]: g for g in got}
            self.assertEqual(len(got), 10, r.stderr)
            self.assertEqual(by[1]["result"]["protocolVersion"], "2025-06-18")
            self.assertIn("identify", [t["name"] for t in by[2]["result"]["tools"]])
            self.assertIn("com.kalagas.hello", by[3]["result"]["content"][0]["text"])
            for i, why in ((4, "outside"), (6, "missing"), (8, "inside")):
                self.assertTrue(by[i]["result"]["isError"])
                self.assertIn(why, by[i]["result"]["content"][0]["text"])
            self.assertIn("a.txt:2: find me", by[5]["result"]["content"][0]["text"])
            self.assertFalse(by[7]["result"]["isError"], by[7])
            self.assertEqual(by[9]["error"]["code"], -32601)
            self.assertEqual(by[None]["error"]["code"], -32700)


if __name__ == "__main__":
    unittest.main()
