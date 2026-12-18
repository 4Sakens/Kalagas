"""What changed between two builds of an app."""
from __future__ import annotations

from .identify import _identify
from .package import Package, human
from .web import jni


def _load(path):
    with Package(path) as pkg:
        files = {n: (i.CRC, i.file_size) for n, (_, i) in pkg.entries.items() if not n.startswith("META-INF/")}
        return _identify(pkg), files


def compare(a, b) -> dict:
    (ia, fa), (ib, fb) = _load(a), _load(b)

    def sets(x, y):
        return {"added": sorted(set(y) - set(x)), "removed": sorted(set(x) - set(y))}

    facts = {}
    for key in ("package", "version_name", "version_code", "min_sdk", "target_sdk", "gles", "launcher"):
        if ia["app"].get(key) != ib["app"].get(key):
            facts[key] = [ia["app"].get(key), ib["app"].get(key)]
    for key in ("name", "unity_version", "il2cpp_metadata_version", "bundle"):
        if ia["engine"].get(key) != ib["engine"].get(key):
            facts["engine " + key] = [ia["engine"].get(key), ib["engine"].get(key)]
    changed = sorted((n for n in fa.keys() & fb.keys() if fa[n] != fb[n]), key=lambda n: -abs(fb[n][1] - fa[n][1]))
    methods = [{m["prototype"] for m in jni.analyse(p)} for p in (a, b)]
    return {"size": [ia["size"], ib["size"]], "facts": facts, "files": sets(fa, fb),
            "changed": [{"file": n, "before": fa[n][1], "after": fb[n][1]} for n in changed],
            "permissions": sets(ia["app"].get("permissions") or [], ib["app"].get("permissions") or []),
            "native_methods": sets(*methods)}


def render(r, limit=25) -> str:
    out = [f"Size: {human(r['size'][0])} to {human(r['size'][1])}"]
    out += [f"{k}: {x} to {y}" for k, (x, y) in r["facts"].items()]
    for title, d in (("Permissions", r["permissions"]), ("Native methods", r["native_methods"]), ("Files", r["files"])):
        for sign, names in (("+", d["added"]), ("-", d["removed"])):
            if names:
                out += ["", f"{title} {'added' if sign == '+' else 'removed'}: {len(names)}"] + [f"  {sign} {n}" for n in names[:limit]]
                if len(names) > limit:
                    out.append(f"  and {len(names) - limit} more")
    if c := r["changed"]:
        out += ["", f"Files changed: {len(c)}"] + [f"  {x['file']}  {human(x['before'])} to {human(x['after'])}" for x in c[:limit]]
        if len(c) > limit:
            out.append(f"  and {len(c) - limit} more")
    if len(out) == 1:
        out.append("No differences outside the signature.")
    return "\n".join(out)
