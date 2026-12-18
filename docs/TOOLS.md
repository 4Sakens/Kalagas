# Tools

Made from `kalagas/data/tools.json`. Versions and activity checked 2026-12-17.

## Java, smali and resources

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Apktool](https://github.com/iBotPeaches/Apktool) | Decode resources and smali, then build the APK again | 3.0.3 | Apache-2.0 | `kalagas tools install` |
| [JADX](https://github.com/skylot/jadx) | DEX to readable Java | 1.5.7 | Apache-2.0 | `kalagas tools install` |
| [APKEditor](https://github.com/REAndroid/APKEditor) | Merge split APKs and XAPKs into one installable APK; edit obfuscated resources | 1.4.9 | Apache-2.0 | `kalagas tools install` |
| [Vineflower](https://github.com/Vineflower/vineflower) | Second-opinion Java decompiler for methods JADX fails on | 1.12.0 | Apache-2.0 | `kalagas tools install` |
| [dex2jar](https://github.com/pxb1988/dex2jar) | DEX to JAR, the input TeaVM, CheerpJ and JWebAssembly expect | 2.4 | Apache-2.0 | `kalagas tools install` |
| [smali / baksmali](https://github.com/google/smali) | Dalvik assembler and disassembler. Already inside Apktool | 3.0.10 | BSD-3-Clause | used by a template or another tool |
| [Androguard](https://github.com/androguard/androguard) | Python API for call graphs and cross references | 4.1.4 | Apache-2.0 | `kalagas tools install` |
| [JADX-AI-MCP](https://github.com/zinja-coder/jadx-ai-mcp) | Lets an AI agent query an open JADX session |  | Apache-2.0 | by hand |

- **smali / baksmali**: JesusFreke/smali has had no commits since March 2022; this is the maintained continuation.
- **JADX-AI-MCP**: JADX plugin plus Python server

## Signing

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [uber-apk-signer](https://github.com/patrickfav/uber-apk-signer) | Align, sign and verify without an Android SDK | 1.3.0 | Apache-2.0 | `kalagas tools install` |

## Unity

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [AssetRipper](https://github.com/AssetRipper/AssetRipper) | Unity build to an openable Unity project. Kalagas drives it headless over its local HTTP API | 2.0.0 | GPL-3.0 | `kalagas tools install` |
| [Cpp2IL](https://github.com/SamboyCoding/Cpp2IL) | IL2CPP to .NET assemblies, with experimental method body recovery | 2022.1.0-pre-release.21 | MIT | `kalagas tools install` |
| [Il2CppInspectorRedux](https://github.com/LukeFZ/Il2CppInspectorRedux) | C# stubs, dummy DLLs and Ghidra/IDA scripts; keeps up with new metadata versions | 2026.2 | AGPL-3.0 | `kalagas tools install` |
| [Il2CppDumper](https://github.com/Perfare/Il2CppDumper) | Classic IL2CPP dumper with Ghidra and IDA scripts | 6.7.46 | MIT | `kalagas tools install` |
| [UnityPy](https://github.com/K0lb3/UnityPy) | Read and write Unity assets from Python; powers `kalagas unity` | 1.25.4 | MIT | `kalagas tools install` |
| [ILSpy (ilspycmd)](https://github.com/icsharpcode/ILSpy) | Mono game DLLs to a C# project from the command line | 11.3 | MIT | `dotnet tool install` |
| [dnSpyEx](https://github.com/dnSpyEx/dnSpy) | Debug and edit .NET assemblies in a Windows GUI | 6.6.0 | GPL-3.0 | by hand |
| [AssetStudioMod](https://github.com/aelurum/AssetStudio) | Browse and export Unity assets in a GUI | 0.20.0 | MIT | by hand |
| [UABEA / UABEANext](https://github.com/nesrak1/UABEA) | Edit single assets inside bundles by hand. The author is moving to UABEANext |  | MIT | by hand |
| [AssetsTools.NET](https://github.com/nesrak1/AssetsTools.NET) | .NET library for writing your own Unity asset editors |  | MIT | for developers |

- **AssetRipper**: Version 2 also serves MCP over HTTP from the running app
- **Il2CppDumper**: Last commit July 2024, documented up to Unity 2022.2. Use Il2CppInspectorRedux or Cpp2IL for newer games.
- **AssetStudioMod**: Perfare/AssetStudio has had no commits since June 2022; this fork is active.

## Native code

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Ghidra](https://github.com/NationalSecurityAgency/ghidra) | Decompile .so files to C | 12.2 | Apache-2.0 | by hand |
| [Ghidra MCP](https://github.com/bethington/ghidra-mcp) | Lets an AI agent rename, retype and read functions in Ghidra live |  | Apache-2.0 | by hand |
| [objdiff](https://github.com/encounter/objdiff) | Compare your recompiled function with the original, instruction by instruction |  | Apache-2.0 OR MIT | by hand |
| [Mizuchi](https://github.com/macabeus/mizuchi) | Automates the matching-decompilation loop with AI and compilers |  | MIT | by hand |

- **Ghidra MCP**: Install the Ghidra extension plus its bridge

## Other engines

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Godot RE Tools](https://github.com/GDRETools/gdsdecomp) | Recover a full Godot project from an APK or PCK | 2.7.4 | MIT | `kalagas tools install` |
| [UndertaleModTool CLI](https://github.com/UnderminersTeam/UndertaleModTool) | GameMaker code, sprites, rooms and strings | 0.8.4.1 | GPL-3.0 | `kalagas tools install` |
| [hermes-dec](https://github.com/P1sec/hermes-dec) | React Native Hermes bytecode to JavaScript-like code | 0.1.8 | AGPL-3.0 | `kalagas tools install` |
| [blutter](https://github.com/worawit/blutter) | Flutter (Dart AOT) symbols and structure, arm64 only |  | MIT | by hand |
| [vgmstream](https://github.com/vgmstream/vgmstream) | Convert odd game audio formats to WAV | r2168 | ISC | by hand |

## Web ports

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Emscripten](https://github.com/emscripten-core/emscripten) | C and C++ to WebAssembly, with GLES to WebGL and OpenAL to WebAudio |  | MIT OR NCSA | by hand |
| [TeaVM](https://github.com/konsoletyper/teavm) | Java bytecode to JavaScript or WebAssembly GC, ahead of time | 0.17.1 | Apache-2.0 | used by a template or another tool |
| [gdx-teavm](https://github.com/xpenatan/gdx-teavm) | libGDX games in the browser through TeaVM | 1.7.1 | Apache-2.0 | used by a template or another tool |
| [CheerpJ](https://github.com/leaningtech/cheerpj-meta) | Runs unmodified desktop JARs in a browser JVM. Has no android.* classes |  | Proprietary; free for personal and hobby use, business use needs a licence | used by a template or another tool |
| [JWebAssembly](https://github.com/i-net-software/JWebAssembly) | Small Java bytecode to Wasm compiler. Good for pure logic; DOM library unfinished |  | Apache-2.0 | used by a template or another tool |
| [gl4es](https://github.com/ptitSeb/gl4es) | OpenGL 1.x/2.x on GLES2, useful when a game uses the fixed-function pipeline |  | MIT | used by a template or another tool |
| [love.js](https://github.com/Davidobot/love.js) | LÖVE games in the browser | 11.4.1 | MIT | `npx` |

- **Emscripten**: Install with emsdk.
- **TeaVM**: Pulled in by Gradle from the generated scaffold.
- **gdx-teavm**: Pulled in by Gradle from the generated scaffold.
- **CheerpJ**: Loaded from a CDN; this repository holds examples and issues, not the runtime source.
