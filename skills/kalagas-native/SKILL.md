---
name: kalagas-native
description: Understand and rebuild C or C++ code from an Android .so library with Ghidra and the JNI map. Use for native games, NDK engines, or any question about what a .so does.
---

# Native code

```
python -m kalagas jni APP                       # Java methods and the functions behind them
python -m kalagas jni APP --stubs exports.c     # the same, as C stubs with exact signatures
python -m kalagas web symbols APP               # what the library calls from Android
python -m kalagas web lift APP --scan           # how much the recompiler can translate
```

1. Load the `arm64-v8a` library in Ghidra. Fall back to `armeabi-v7a`.
2. Give each `Java_*` function its real signature from the JNI list. `JNIEnv *` typing makes the rest readable.
3. If methods show as `run time`, find `RegisterNatives` in `JNI_OnLoad`. Its table holds name, signature and function pointer.
4. Identify open libraries by their strings (zlib, libpng, Box2D, Lua, FMOD, Cocos2d-x) and use their public source instead of decompiling them.
5. Name functions from strings, log messages and callers. Build structs from repeated offsets.

With an AI agent, connect a Ghidra MCP server so you can rename and retype inside the project. See `docs/TOOLS.md`.

## Rebuilding a function

- **Functional**: same behaviour, clean code. The right choice for a port.
- **Matching**: compiles to the same bytes. Needs the original compiler; check with objdiff. Choose it for preservation.

Check each rebuilt function with inputs and outputs recorded from the original. Watch for 32-bit pointers in structs, `char` being unsigned on ARM and signed elsewhere, unaligned reads, and NEON intrinsics.
