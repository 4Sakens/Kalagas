# What has been tested

Checked in December 2026. The automated tests run on Linux, Windows and macOS; everything else below was run on Linux.

| Part | State |
| --- | --- |
| `identify`, `plan`, `jni`, `web symbols` | Automated tests, on an APK built for this repository and on synthetic packages |
| Decompile, translate, rebuild, sign, decompile again | Run end to end with Apktool 3.0.3 and Android's apksigner |
| JNI bridge and Android shims | Compiled with Emscripten 3.1.6 and run with AddressSanitizer |
| Native and HTML5 starters | Built and run in desktop Chrome: drawing, sound unlock, split files, thread isolation, keyboard to touch |
| Recompiler (`web lift`) | Every supported instruction compared with an emulator; real libraries run natively and as WebAssembly; two test apps run in Chrome, one with threads, C++ exceptions and two libraries. See [LIFT.md](LIFT.md) |
| `report`, `compare`, `web test`, `web optimize`, `web deploy` | Automated tests. The GitHub Pages workflow itself has not been run |
| MCP server | Automated test of a full session |

## Not yet run

These stages are written from each tool's documentation or source code and still need a first real run. Please open an issue with `report.json` if one misbehaves.

- `unity export`, `inspect`, `text` and `apply` on a real Unity file (only the logic around UnityPy is tested)
- JADX, APKEditor (split packages), uber-apk-signer
- AssetRipper, Cpp2IL, Il2CppInspectorRedux, Godot RE Tools, UndertaleModTool, hermes-dec
- The Unity, Godot, libGDX and Java web starters, which need those editors or Gradle
- Decompiling and rebuilding on Windows and macOS
- A real iPad, and any full commercial game, including Unity ones

The `Tools` workflow in GitHub Actions is written to run JADX, APKEditor and uber-apk-signer on all three systems. It only starts by hand, from the Actions tab, and has not been run yet.

[FEATURES.md](FEATURES.md) lists every feature and its state.
