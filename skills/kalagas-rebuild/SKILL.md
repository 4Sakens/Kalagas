---
name: kalagas-rebuild
description: Turn an edited Apktool folder back into an installable, signed APK, and fix build or install errors. Use after changing smali, resources or assets.
---

# Rebuild

```
python -m kalagas build work/apktool -o rebuilt.apk
adb install rebuilt.apk
```

This runs Apktool, aligns files (16 KB for `.so` files), signs, and checks the result. Without options it uses a debug key made on this computer. For your own key, set `KALAGAS_KS_PASS` and pass `--keystore` and `--alias`.

**Warn the person before they install:** a re-signed app cannot update the original. They must uninstall the original first, which erases its local saves.

| Problem | Cause and fix |
| --- | --- |
| `INSTALL_FAILED_UPDATE_INCOMPATIBLE` | The original is still installed |
| `INSTALL_FAILED_MISSING_SPLIT` | You built only the base APK. Decompile the whole XAPK or APKS so it is merged first |
| `INSTALL_FAILED_NO_MATCHING_ABIS` | The phone's CPU type has no folder in `lib/` |
| aapt2 reports a resource error | The line it names is usually your last edit; check escapes and `&` |
| Crash at start, `VerifyError` | A smali edit broke registers. Check `.locals` |
| Works, but login, purchases or online play fail | The service checks the signature. That is its decision; do not work around it |

Make one change, build, install, look, then make the next. `adb logcat --pid=$(adb shell pidof PACKAGE)` shows crashes.
