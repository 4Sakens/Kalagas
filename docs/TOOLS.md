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
| [Bytecode Viewer](https://github.com/Konloch/bytecode-viewer) | Several Java decompilers side by side in one window |  | GPL-3.0 | by hand |
| [APKiD](https://github.com/rednaga/APKiD) | Names the packer, protector or compiler behind an app | 3.2.0 | GPL-3.0 or commercial | `kalagas tools install` |
| [bundletool](https://github.com/google/bundletool) | Turns an AAB into APKs. Last commit December 2025 |  | Apache-2.0 | by hand |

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
| [UnityDataTools](https://github.com/Unity-Technologies/UnityDataTools) | Unity's own analyser for asset bundles: sizes, references and duplicates in a database |  | Unity Companion License | by hand |
| [UABE](https://github.com/SeriousCache/UABE) | The original asset bundle editor. No commits since March 2023; prefer UABEANext |  | MIT-style, see repository | by hand |
| [Il2CppInterop](https://github.com/BepInEx/Il2CppInterop) | Call IL2CPP game code from .NET mods |  | LGPL-3.0 | for developers |
| [Mono.Cecil](https://github.com/jbevain/cecil) | Read and edit .NET assemblies from code |  | MIT | for developers |
| [AsmResolver](https://github.com/Washi1337/AsmResolver) | Read and edit .NET assemblies, including damaged ones |  | MIT | for developers |

- **AssetRipper**: Version 2 also serves MCP over HTTP from the running app
- **Il2CppInspectorRedux**: djkaty/Il2CppInspector has had no commits since November 2021; this fork continues it.
- **Il2CppDumper**: Last commit July 2024, documented up to Unity 2022.2. Use Il2CppInspectorRedux or Cpp2IL for newer games.
- **AssetStudioMod**: Perfare/AssetStudio (also found as UnityStudio) has had no commits since June 2022; this fork is active.

## Native code

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Ghidra](https://github.com/NationalSecurityAgency/ghidra) | Decompile .so files to C | 12.2 | Apache-2.0 | by hand |
| [Ghidra MCP](https://github.com/bethington/ghidra-mcp) | Lets an AI agent rename, retype and read functions in Ghidra live |  | Apache-2.0 | by hand |
| [objdiff](https://github.com/encounter/objdiff) | Compare your recompiled function with the original, instruction by instruction |  | Apache-2.0 OR MIT | by hand |
| [Mizuchi](https://github.com/macabeus/mizuchi) | Automates the matching-decompilation loop with AI and compilers |  | MIT | by hand |
| [radare2](https://github.com/radareorg/radare2) | Scriptable disassembler for the terminal |  | LGPL-3.0 and others | by hand |
| [Rizin](https://github.com/rizinorg/rizin) | Scriptable disassembler, with a stable command set |  | LGPL-3.0 and others | by hand |
| [Cutter](https://github.com/rizinorg/cutter) | Graphical front end for Rizin, with Ghidra's decompiler |  | GPL-3.0 | by hand |
| [LIEF](https://github.com/lief-project/LIEF) | Read and change ELF, DEX and OAT files from Python | 1.0.0 | Apache-2.0 | `kalagas tools install` |
| [RetDec](https://github.com/avast/retdec) | Machine code to C through LLVM. Rarely updated |  | MIT | by hand |
| [Binary Ninja API](https://github.com/Vector35/binaryninja-api) | Scripts for the commercial Binary Ninja |  | MIT (the program itself is paid) | for developers |
| [elfconv](https://github.com/yomaytk/elfconv) | Whole ARM64 Linux programs to WebAssembly. For Android libraries with JNI and OpenGL, use `kalagas web lift` |  | Apache-2.0 | by hand |
| [androidrecomp (extended fork)](https://github.com/lmaogoodcodenotreally/androidrecomp) | Recompile big ARM64 Android games into desktop programs. Has threads, C++ exceptions and several libraries |  | MIT | by hand |
| [AndroidRecomp (ARMv7)](https://github.com/jessicanataliagta/AndroidRecomp) | Run older 32-bit Android games on Windows through per-game profiles |  | MIT | by hand |

- **Ghidra MCP**: Install the Ghidra extension plus its bridge
- **androidrecomp (extended fork)**: Fork of sp00nznet/androidrecomp with 17 more commits. Desktop only: it has no browser target. Kalagas does not run it.
- **AndroidRecomp (ARMv7)**: Translates code while the game runs, so it cannot be used for a web build. Based on PvZ2Native. The author says it is not maintained.

## Other engines

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Godot RE Tools](https://github.com/GDRETools/gdsdecomp) | Recover a full Godot project from an APK or PCK | 2.7.4 | MIT | `kalagas tools install` |
| [UndertaleModTool CLI](https://github.com/UnderminersTeam/UndertaleModTool) | GameMaker code, sprites, rooms and strings | 0.8.4.1 | GPL-3.0 | `kalagas tools install` |
| [hermes-dec](https://github.com/P1sec/hermes-dec) | React Native Hermes bytecode to JavaScript-like code | 0.1.8 | AGPL-3.0 | `kalagas tools install` |
| [blutter](https://github.com/worawit/blutter) | Flutter (Dart AOT) symbols and structure, arm64 only |  | MIT | by hand |
| [vgmstream](https://github.com/vgmstream/vgmstream) | Convert odd game audio formats to WAV | r2168 | ISC | by hand |

## Models, textures, sound

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Blender](https://github.com/blender/blender) | Repair and convert 3D models; scriptable from Python |  | GPL-3.0 | by hand |
| [Assimp](https://github.com/assimp/assimp) | Convert between about 40 model formats |  | BSD-3-Clause | by hand |
| [FBX2glTF](https://github.com/facebookincubator/FBX2glTF) | FBX to glTF. No commits since 2020; Blender is the safer choice |  | BSD-3-Clause | by hand |
| [glTF Transform](https://github.com/donmccurdy/glTF-Transform) | Shrink glTF models: duplicates, meshes and textures |  | MIT | `npx` |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | Simplify and compress meshes with gltfpack |  | MIT | `npx` |
| [FFmpeg](https://github.com/FFmpeg/FFmpeg) | Convert sound and video; used by `kalagas web optimize` |  | LGPL-2.1 or GPL-2.0 | by hand |
| [ImageMagick](https://github.com/ImageMagick/ImageMagick) | Convert and batch edit pictures |  | ImageMagick License | by hand |
| [KTX-Software](https://github.com/KhronosGroup/KTX-Software) | Make KTX2 textures that every GPU can use |  | Apache-2.0 and others | by hand |
| [Basis Universal](https://github.com/BinomialLLC/basis_universal) | One small texture file that turns into ASTC, ETC or BC on the device. Replaces Crunch |  | Apache-2.0 | by hand |
| [Crunch](https://github.com/BinomialLLC/crunch) | Unpacks old .crn textures. Use Basis Universal for new work |  | Public domain | by hand |

## Web compilers and runtimes

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Emscripten](https://github.com/emscripten-core/emscripten) | C and C++ to WebAssembly, with GLES to WebGL and OpenAL to WebAudio |  | MIT OR NCSA | by hand |
| [TeaVM](https://github.com/konsoletyper/teavm) | Java bytecode to JavaScript or WebAssembly GC, ahead of time | 0.17.1 | Apache-2.0 | used by a template or another tool |
| [gdx-teavm](https://github.com/xpenatan/gdx-teavm) | libGDX games in the browser through TeaVM | 1.7.1 | Apache-2.0 | used by a template or another tool |
| [CheerpJ](https://github.com/leaningtech/cheerpj-meta) | Runs unmodified desktop JARs in a browser JVM. Has no android.* classes |  | Proprietary; free for personal and hobby use, business use needs a licence | used by a template or another tool |
| [JWebAssembly](https://github.com/i-net-software/JWebAssembly) | Small Java bytecode to Wasm compiler. Good for pure logic; DOM library unfinished |  | Apache-2.0 | used by a template or another tool |
| [gl4es](https://github.com/ptitSeb/gl4es) | OpenGL 1.x/2.x on GLES2, useful when a game uses the fixed-function pipeline |  | MIT | used by a template or another tool |
| [love.js](https://github.com/Davidobot/love.js) | LÖVE games in the browser | 11.4.1 | MIT | `npx` |
| [Binaryen (wasm-opt)](https://github.com/WebAssembly/binaryen) | Shrinks WebAssembly; used by `kalagas web optimize` |  | Apache-2.0 | by hand |
| [WABT](https://github.com/WebAssembly/wabt) | Read WebAssembly as text and check it |  | Apache-2.0 | by hand |
| [wasi-sdk](https://github.com/WebAssembly/wasi-sdk) | C and C++ to WebAssembly without browser parts |  | Apache-2.0 | by hand |

- **Emscripten**: Install with emsdk.
- **TeaVM**: Pulled in by Gradle from the generated scaffold.
- **gdx-teavm**: Pulled in by Gradle from the generated scaffold.
- **CheerpJ**: Loaded from a CDN; this repository holds examples and issues, not the runtime source.

## Web game engines

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [three.js](https://github.com/mrdoob/three.js) | 3D scenes; the usual choice for rebuilding a game by hand |  | MIT | `npx` |
| [Babylon.js](https://github.com/BabylonJS/Babylon.js) | 3D engine with physics, animation and an inspector |  | Apache-2.0 | `npx` |
| [PlayCanvas](https://github.com/playcanvas/engine) | 3D engine with an editor, close to how Unity works |  | MIT | `npx` |
| [PixiJS](https://github.com/pixijs/pixijs) | Fast 2D drawing |  | MIT | `npx` |
| [Godot](https://github.com/godotengine/godot) | 2D and 3D editor with a web export |  | MIT | by hand |
| [Bevy](https://github.com/bevyengine/bevy) | Rust engine that builds to WebAssembly |  | MIT OR Apache-2.0 | by hand |

## Replacing Android features

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Capacitor](https://github.com/ionic-team/capacitor) | One code base for web and Android; many plugins have web versions |  | MIT | `npx` |
| [Cordova](https://github.com/apache/cordova) | The older web-to-app wrapper |  | Apache-2.0 | `npx` |
| [Tauri](https://github.com/tauri-apps/tauri) | Package a finished web port as a small desktop or mobile app |  | MIT OR Apache-2.0 | `npx` |
| [PWABuilder](https://github.com/pwa-builder/PWABuilder) | Turns a web port into store packages |  | MIT | by hand |
| [localForage](https://github.com/localForage/localForage) | Simple saves in IndexedDB. No commits since July 2024, but stable |  | Apache-2.0 | `npx` |
| [howler.js](https://github.com/goldfire/howler.js) | Simple web sound, with fallbacks for older browsers |  | MIT | `npx` |

## Testing

| Tool | What for | Version | Licence | Get it |
| --- | --- | --- | --- | --- |
| [Playwright](https://github.com/microsoft/playwright) | Drives a real browser; used by `kalagas web test` | 1.66.0 | Apache-2.0 | `kalagas tools install` |
| [Puppeteer](https://github.com/puppeteer/puppeteer) | Drives Chrome from Node.js |  | Apache-2.0 | `npx` |
| [Lighthouse](https://github.com/GoogleChrome/lighthouse) | Page speed and quality report |  | Apache-2.0 | `npx` |
| [Sentry](https://github.com/getsentry/sentry-javascript) | Collects errors from players after release |  | MIT | `npx` |
