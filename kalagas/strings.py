"""Translation round trip for Android text: export, check, apply.

Works on a folder decoded by Apktool. Inline tags and format placeholders are kept and verified,
because a lost %1$s crashes the app at run time.
"""
from __future__ import annotations

import json
import re
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path
from xml.sax.saxutils import escape

from . import KalagasError

FILES = ("strings.xml", "arrays.xml", "plurals.xml")
PLACEHOLDER = re.compile(r"%(?:\d+\$)?[-#+ 0,(]*\d*(?:\.\d+)?[a-zA-Z]|%%|\{\w*\}|\$\{\w+\}")
TAG = re.compile(r"</?([A-Za-z][\w:]*)[^>]*>")
LIBRARY = re.compile(r"^(abc_|mtrl_|m3_|common_google_|com_facebook_|exo_|firebase_|gcm_|google_|androidx_|"
                     r"appbar_|bottomsheet_|character_counter_|material_|path_password_|status_bar_notification)")
LANG = re.compile(r"^[a-z]{2,3}(-r[A-Z]{2})?$|^b\+[a-z]{2,3}(\+[A-Za-z0-9]{2,8})*$")


def qualifier(lang: str) -> str:
    """es, pt-BR, zh-Hans or an Android qualifier, as Android writes it."""
    if LANG.match(lang):
        return lang
    parts = lang.replace("_", "-").split("-")
    q = parts[0].lower()
    if len(parts) == 2 and len(parts[1]) == 2:
        q += "-r" + parts[1].upper()
    elif len(parts) > 1:
        q = "b+" + "+".join([parts[0].lower(), *parts[1:]])
    if not LANG.match(q):
        raise KalagasError(f"{lang!r} is not a language code Android understands (try es, pt-BR or zh-Hans)")
    return q


def _inner(el) -> str:
    """Element content as XML, keeping inline tags such as <b>."""
    text = escape(el.text or "")
    for child in el:
        text += ET.tostring(child, encoding="unicode")
    return text


def _load(values: Path):
    for name in FILES:
        path = values / name
        if not path.is_file():
            continue
        try:
            root = ET.parse(path).getroot()
        except ET.ParseError as exc:
            raise KalagasError(f"{path} is not valid XML: {exc}") from exc
        for el in root:
            key = el.get("name")
            if el.tag == "string":
                yield name, f"string/{key}", el
            elif el.tag in ("string-array", "plurals"):
                for i, item in enumerate(el.findall("item")):
                    yield name, f"{el.tag}/{key}/{item.get('quantity') or i}", item


def collect(decoded, include_library=False) -> dict[str, str]:
    values = Path(decoded) / "res" / "values"
    if not values.is_dir():
        raise KalagasError(f"{values} not found. Point this at a folder made by Apktool")
    out = {}
    for _, key, el in _load(values):
        text = _inner(el)
        name = key.split("/")[1]
        if not text.strip() or el.get("translatable") == "false" or text.startswith(("@", "?")):
            continue
        if not include_library and LIBRARY.match(name):
            continue
        out[key] = decode(text)
    return out


def export(decoded, dest, lang, include_library=False) -> int:
    src = collect(decoded, include_library)
    done = {}
    existing = Path(decoded) / "res" / f"values-{qualifier(lang)}"
    if existing.is_dir():
        done = {k: decode(_inner(el)) for _, k, el in _load(existing)}
    data = {"kalagas": "strings/1", "language": lang,
            "rules": "Fill in target. Keep every placeholder (%s, %1$d, {name}), tag and \\n exactly as in source.",
            "strings": [{"key": k, "source": v, "target": done.get(k, "")} for k, v in src.items()]}
    Path(dest).write_text(json.dumps(data, indent=1, ensure_ascii=False), "utf-8")
    return len(src)


def _read(path) -> dict:
    try:
        data = json.loads(Path(path).read_text("utf-8-sig"))
        rows = data["strings"]
        assert all(isinstance(r["key"], str) and isinstance(r.get("target", ""), str) for r in rows)
        return data
    except (OSError, ValueError, KeyError, TypeError, AssertionError) as exc:
        raise KalagasError(f"{path} is not a Kalagas strings file ({exc.__class__.__name__})") from exc


def _placeholders(text):
    return Counter(PLACEHOLDER.findall(text))


def check(path, decoded=None) -> list[dict]:
    """Every problem found. level is "error" when applying it would break the build or the app."""
    problems = []
    truth = collect(decoded, True) if decoded else None
    seen = set()
    for r in _read(path)["strings"]:
        key, target = r["key"], r.get("target", "")
        source = truth.get(key) if truth is not None else r.get("source", "")

        def add(level, msg):
            problems.append({"key": key, "level": level, "problem": msg})

        if key in seen:
            add("error", "listed twice")
        seen.add(key)
        if source is None:
            add("error", "no such string in this app")
            continue
        if not target.strip():
            add("missing", "not translated yet")
            continue
        want, got = _placeholders(source), _placeholders(target)
        if want != got:
            lost, extra = list((want - got).elements()), list((got - want).elements())
            add("error", "placeholders differ:" + (f" lost {', '.join(lost)}" if lost else "")
                + (f" added {', '.join(extra)}" if extra else ""))
        if Counter(TAG.findall(source)) != Counter(TAG.findall(target)):
            add("error", "inline tags differ")
        try:
            ET.fromstring(f"<x xmlns:xliff='urn:x'>{target}</x>")
        except ET.ParseError:
            add("error", "not valid XML; write & as &amp; and < as &lt;")
        if source.count("\\n") != target.count("\\n"):
            add("warning", "different number of line breaks")
        if len(source) > 8 and len(target) > 2.5 * len(source):
            add("warning", "much longer than the source; it may not fit on screen")
    return problems


ESCAPE = re.compile(r"\\(u[0-9a-fA-F]{4}|.)", re.S)


def _segments(text, fn):
    """Apply fn to the text between inline tags."""
    return "".join(p if p.startswith("<") else fn(p) for p in re.split(r"(<[^>]+>)", text))


def decode(text: str) -> str:
    """Android resource text to what a translator should see: no quoting tricks, line breaks as \\n."""
    def segment(t):
        out, quoted, i = [], False, 0
        while i < len(t):
            if m := ESCAPE.match(t, i):
                c = m[1]
                out.append(chr(int(c[1:], 16)) if len(c) == 5 else c if c in "'\"@?" else m[0])
                i = m.end()
                continue
            c = t[i]
            if c == '"':
                quoted = not quoted
            elif c in "\n\r\t" and quoted:
                out.append({"\n": r"\n", "\t": r"\t"}.get(c, ""))
            elif c.isspace() and not quoted and c != "\u00a0":
                if not (i and t[i - 1].isspace()):  # unquoted runs of white space show as one space
                    out.append(" ")
            else:
                out.append(c)
            i += 1
        return "".join(out)

    return _segments(text, segment)


def encode(text: str) -> str:
    """The reverse of decode, written so that aapt2 reads back exactly the same text."""
    def segment(t):
        t = t.replace("\r", "").replace("\n", r"\n").replace("\t", r"\t")
        t = re.sub(r"(\\.)|(['\"])", lambda m: m[1] or "\\" + m[2], t)
        return re.sub(r"(?<= ) ", lambda m: r"\u0020", t)

    text = _segments(text, segment)
    text = re.sub(r"^ | $", lambda m: r"\u0020", text)
    return "\\" + text if text[:1] in ("@", "?") else text


def apply(path, decoded, lang=None, allow_errors=False) -> dict:
    data = _read(path)
    errors = [p for p in check(path, decoded) if p["level"] == "error"]
    if errors and not allow_errors:
        raise KalagasError(f"{len(errors)} translations would break the app, so nothing was written:\n" +
                           "\n".join(f"  {p['key']}: {p['problem']}" for p in errors[:20]))
    bad = {p["key"] for p in errors}
    q = qualifier(lang or data["language"])
    values = Path(decoded) / "res" / "values"
    dest = values.with_name(f"values-{q}")
    old = {k: _inner(el) for _, k, el in _load(dest)} if dest.is_dir() else {}
    new = {r["key"]: encode(r["target"]) for r in data["strings"]
           if r.get("target", "").strip() and r["key"] not in bad}
    # A translated array replaces the whole array, so untranslated items fall back to the source.
    base = {k: (f, _inner(el)) for f, k, el in _load(values)}
    merged = {**old, **new}
    groups: dict[str, dict] = {name: {} for name in FILES}
    for key, (fname, source) in base.items():
        kind, name, *rest = key.split("/")
        bucket = groups[fname].setdefault((kind, name), {})
        bucket[rest[0] if rest else ""] = (merged.get(key), source)
    dest.mkdir(parents=True, exist_ok=True)
    for fname, items in groups.items():
        lines = []
        for (kind, name), parts in items.items():
            if all(t is None for t, _ in parts.values()):
                continue
            if kind == "string":
                lines.append(f'    <string name="{name}">{parts[""][0]}</string>')
                continue
            lines.append(f'    <{kind} name="{name}">')
            for k, (target, source) in parts.items():
                attr = f' quantity="{k}"' if kind == "plurals" else ""
                lines.append(f"        <item{attr}>{source if target is None else target}</item>")
            lines.append(f"    </{kind}>")
        if lines:
            (dest / fname).write_text('<?xml version="1.0" encoding="utf-8"?>\n<resources>\n' +
                                      "\n".join(lines) + "\n</resources>\n", "utf-8")
    return {"folder": str(dest), "applied": len(new), "skipped": len(bad)}
