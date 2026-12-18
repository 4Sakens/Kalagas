---
name: kalagas-unity
description: Recover a Unity game from an Android package, for both Mono and IL2CPP builds. Use when identify reports Unity, or when you see libil2cpp.so, global-metadata.dat or Assembly-CSharp.dll.
---

# Unity

| | Mono | IL2CPP |
| --- | --- | --- |
| Where code is | `Assembly-CSharp.dll` | `libil2cpp.so` plus `global-metadata.dat` |
| What you get back | Real C# | Names and signatures; bodies are partial |
| Web rebuild | Realistic | Rewrite the bodies |

```
python -m kalagas tools install assetripper cpp2il il2cppinspector
python -m kalagas decompile APP -o work
```

## Mono

1. `dotnet tool install -g ilspycmd`, then `ilspycmd -p -o work/csharp work/raw/assets/bin/Data/Managed/Assembly-CSharp.dll`.
2. Open `work/unity-project` in the Unity version from `identify`. A different version rewrites assets and adds new errors.
3. Fix compile errors file by file before touching scenes.

## IL2CPP

1. `work/cpp2il-cs` has every class, field and method signature. `work/cpp2il-dll` has recovered bodies; open it in ILSpy, which copes with broken IL better than dnSpy.
2. For a body that matters, load `libil2cpp.so` in Ghidra and run the script from `work/il2cpp-ghidra` to name the functions.
3. Write the C# again from the Ghidra output. Compare behaviour with the running game, not only the code.
4. Work in this order: data classes, save format, core rules, then screens and effects.

If one IL2CPP tool rejects the metadata version, try the others in this order: Il2CppInspectorRedux, Cpp2IL, Il2CppDumper.

## Expect these

- Shaders usually come back as stand-ins. Pink objects mean a shader needs writing again.
- Fonts, physics layers and tags need checking by hand.
- `python -m kalagas unity export work/raw/assets/bin/Data -o art` exports art without a Unity project.
- `python -m kalagas unity inspect work/raw/assets/bin/Data` lists missing scripts, broken references and which files depend on which.
