---
name: kalagas-translate
description: Translate an Android app or game into another language, with checks that stop broken translations. Use for localisation, language patches, or finding where an app keeps its text.
---

# Translate

```
python -m kalagas decompile APP -o work --only resources
python -m kalagas strings export work/apktool --lang es -o es.json
#   fill in every "target" in es.json
python -m kalagas strings check es.json work/apktool
python -m kalagas strings apply es.json work/apktool
python -m kalagas build work/apktool -o app-es.apk
```

## Writing the targets

- Read the whole file first and settle a short glossary: character names, items, currencies, button verbs.
- Keep every placeholder exactly: `%s`, `%1$d`, `{name}`. You may reorder numbered ones. If the source has two plain `%s`, keep their order.
- Keep tags such as `<b>` and line breaks written as `\n`. Write `&amp;` for &.
- Write quotes normally. Kalagas adds the escapes Android needs.
- Buttons and menus have little room. Prefer a shorter word over an exact one.
- Leave a target empty if you are unsure, and list it for the person.

`check` must report 0 errors before you apply. Then look at the app on a device: text that is cut off is the usual remaining problem.

## Text that is not in strings.xml

| Engine | Where |
| --- | --- |
| Unity | `python -m kalagas unity text FILE -o text.json`, then `unity apply` |
| Godot | `gdre_tools --patch-translations` |
| GameMaker | UndertaleModTool's string export and import scripts |
| RPG Maker | `www/data/*.json` |
| Ren'Py | Its own translation generator |
| Text drawn in images | Edit the image and keep its size |

Check that the font has the letters you need, such as ñ, ğ or Cyrillic. Missing letters show as boxes.
