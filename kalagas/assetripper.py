"""Drive AssetRipper without its window: start it headless, load, export, stop."""
from __future__ import annotations

import socket
import subprocess
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

from . import KalagasError, tools


def _post(base, route, path, timeout):
    body = urllib.parse.urlencode({"Path": str(path)}).encode()

    class NoRedirect(urllib.request.HTTPRedirectHandler):
        def redirect_request(self, *a, **k):
            return None

    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect)
    try:
        opener.open(urllib.request.Request(base + route, data=body), timeout=timeout).read()
    except urllib.error.HTTPError as exc:
        if exc.code not in (301, 302, 303):  # it answers a finished command with a redirect
            raise KalagasError(f"AssetRipper answered {exc.code} to {route}") from exc


def export(app: Path, out: Path, kind="UnityProject", timeout=3600, log=print):
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    logfile = out.parent / "assetripper.log"
    cmd = tools.command("assetripper", "--headless", "--port", port)
    base = f"http://127.0.0.1:{port}"
    with open(logfile, "w") as lf:
        proc = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=lf, stderr=subprocess.STDOUT)
        try:
            for _ in range(120):
                if proc.poll() is not None:
                    raise KalagasError(f"AssetRipper stopped while starting. See {logfile}")
                with socket.socket() as s:
                    if s.connect_ex(("127.0.0.1", port)) == 0:
                        break
                time.sleep(0.5)
            else:
                raise KalagasError("AssetRipper did not start within a minute")
            log("AssetRipper: loading")
            _post(base, "/LoadFile", Path(app).resolve(), timeout)
            log("AssetRipper: exporting (large games can take many minutes)")
            _post(base, f"/Export/{kind}", out, timeout)
        finally:
            proc.terminate()
            try:
                proc.wait(10)
            except subprocess.TimeoutExpired:
                proc.kill()
    if not any(out.iterdir()):
        raise KalagasError(f"AssetRipper exported nothing. See {logfile}")
