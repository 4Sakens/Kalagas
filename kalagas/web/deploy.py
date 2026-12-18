"""Write the files a host needs. Publishing stays with the person: nothing is uploaded here."""
from __future__ import annotations

from pathlib import Path

from .. import KalagasError

PAGES = """name: Publish
# Publishes {folder} to GitHub Pages. Turn it on once: repository Settings, Pages, Source: GitHub Actions.
on:
  push:
    branches: [main]
  workflow_dispatch:
permissions:
  contents: read
  pages: write
  id-token: write
concurrency:
  group: pages
  cancel-in-progress: true
jobs:
  publish:
    runs-on: ubuntu-latest
    environment:
      name: github-pages
      url: ${{{{ steps.deploy.outputs.page_url }}}}
    steps:
      - uses: actions/checkout@v5
      - uses: actions/upload-pages-artifact@v4
        with:
          path: {folder}
      - id: deploy
        uses: actions/deploy-pages@v4
"""
HEADERS = """/*
  Cross-Origin-Opener-Policy: same-origin
  Cross-Origin-Embedder-Policy: require-corp
"""


def deploy(folder, repo=".", host="pages") -> list[str]:
    from .site import audit
    folder, repo = Path(folder), Path(repo)
    if not (folder / "index.html").is_file():
        raise KalagasError(f"{folder} has no index.html")
    bad = [p for p in audit(folder)["problems"] if p["level"] == "error"]
    if bad:
        raise KalagasError("fix these first:\n" + "\n".join(f"  {p['file']}: {p['problem']}" for p in bad[:10]))
    made = []

    def put(path: Path, text):
        if path.exists() and path.read_text("utf-8") != text:
            raise KalagasError(f"{path} already exists and is different; move it away first")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, "utf-8")
        made.append(str(path))

    if host == "netlify":
        put(folder / "_headers", HEADERS)
        return made
    try:
        rel = folder.resolve().relative_to(repo.resolve()).as_posix()
    except ValueError as exc:
        raise KalagasError(f"{folder} must be inside the repository folder {repo}") from exc
    put(repo / ".github" / "workflows" / "pages.yml", PAGES.format(folder=rel))
    put(folder / ".nojekyll", "")
    return made
