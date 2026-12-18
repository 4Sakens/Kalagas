---
name: kalagas-decompile
description: Decompile an Android app to Java, smali, resources and engine files, then find your way around the result. Use after kalagas-start, or when asked how part of an app works.
---

# Decompile and read

```
python -m kalagas tools install --core
python -m kalagas decompile APP -o work
```

Read `work/REPORT.md` first. It lists each stage as ok, skipped (tool missing) or failed (with the reason).

| Folder | Use it for |
| --- | --- |
| `work/java` | Reading. It often does not compile again as it is |
| `work/apktool` | Editing and rebuilding: smali, resources, manifest |
| `work/raw` | Original assets and `.so` files |

## Find things quickly

- Entry point: `app.launcher` in `identify --json`, then `Application` and the launcher activity's `onCreate`.
- Follow text: find the visible words in `res/values/strings.xml`, then search the code for that resource name.
- Follow data: search for `SharedPreferences`, `openOrCreateDatabase`, `getAssets().open`.
- Skip libraries: `androidx`, `com.google`, `kotlin`, ad and analytics packages.

## When a method is missing or wrong

1. Read the same method in `work/apktool/smali*`. Smali is exact; Java is a guess.
2. Try Vineflower on the JAR from dex2jar for a second opinion.
3. Say which version you used when you report what the code does.

## Renaming obfuscated code

Name a class from evidence: strings it uses, Android types it extends, callers. Keep a `names.md` with old name, new name and reason. Do not rename on a hunch.
