# Features

What Kalagas does itself, what it hands to another tool, and what is still open.

**Done** means it works and has been tested. **Untested** means the code is there but has not met real data yet. **Through** means another tool does the work and Kalagas runs or explains it. **Partial** says what is missing.

| # | Feature | State | Where |
| --- | --- | --- | --- |
| 1 | Engine detection | Done | `identify`, 21 engines |
| 2 | Unity version detection | Done | `identify` |
| 3 | Mono or IL2CPP | Done | `identify` |
| 4 | APK and split APK inspection | Done | `identify` |
| 5 | Unity asset extraction | Untested | `unity export`, through UnityPy |
| 6 | Asset dependency mapping | Untested | `unity inspect` |
| 7 | Scene reconstruction | Through | AssetRipper, run by `decompile` |
| 8 | Prefab reconstruction | Through | AssetRipper |
| 9 | Texture and material recovery | Through | AssetRipper; pictures with `unity export` |
| 10 | Animation recovery | Through | AssetRipper |
| 11 | Audio extraction and conversion | Untested / Done | `unity export`; `web optimize --m4a` |
| 12 | Shader compatibility | Partial | `report` checks GLSL files. Compiled Unity shaders are not checked |
| 13 | Script and assembly analysis | Through | JADX, ILSpy, Cpp2IL |
| 14 | IL2CPP metadata analysis | Partial | Version and encryption in `identify`; contents through Cpp2IL and Il2CppInspectorRedux |
| 15 | Native library analysis | Done | `web symbols`, `jni`, `web lift --scan` |
| 16 | Android API dependencies | Done | `report`, 19 groups |
| 17 | Permission analysis | Done | `report` |
| 18 | Billing replacement guidance | Done | `report` and [ANDROID.md](ANDROID.md), for apps you own |
| 19 | Browser input | Done | Touch and mouse in the native starter, keyboard mapping in the page runtime |
| 20 | Browser audio | Partial | Sound unlock and OpenAL work. OpenSL ES is not replaced |
| 21 | Browser saves | Partial | `/save` folder in native ports, not yet tested automatically |
| 22 | Browser networking | Partial | Guidance only |
| 23 | WebGL compatibility | Done | `web symbols`, `report` |
| 24 | WebAssembly compatibility | Done | `web symbols`, `web lift --scan` |
| 25 | Asset conversion | Partial | Pictures and sound. Models through glTF Transform or Blender |
| 26 | Project scaffolding | Done | `web scaffold`. Native and HTML5 are tested; Unity, Godot, libGDX and Java are untested |
| 27 | Code reconstruction help | Done | `web lift`, `jni --stubs` |
| 28 | Missing dependencies | Done | `report` for libraries, `unity inspect` for asset files |
| 29 | Missing scripts | Untested | `unity inspect` |
| 30 | Broken assets | Untested | `unity inspect` |
| 31 | Browser build configuration | Done | `web scaffold` |
| 32 | Browser error detection | Done | `web test`, and on the page itself |
| 33 | Automated gameplay testing | Done | `web test --script`: taps, drags, keys and checks. It does not play by itself |
| 34 | Performance profiling | Partial | Frame rate, slow frames, load time. No function-level profile |
| 35 | Memory optimisation | Partial | Measured by `web test`, capped in the starter |
| 36 | Texture compression | Partial | PNG, JPEG and WebP. GPU formats through KTX-Software or Basis Universal |
| 37 | Model optimisation | Through | glTF Transform, meshoptimizer |
| 38 | Audio optimisation | Done | `web optimize --audio-kbps` |
| 39 | Loading screens | Done | Native starter, with the app's own icon |
| 40 | Deployment files | Done | `web deploy` for GitHub Pages and Netlify |
| 41 | GitHub Pages | Done | `web deploy`. You push; Kalagas publishes nothing itself |
| 42 | Regression testing | Done | `web test --baseline` |
| 43 | Build comparison | Done | `compare` |
| 44 | Recovery reports | Done | `decompile` writes `REPORT.md`; `report -o file.html` |
| 45 | Portability score | Done | `report`. A rule of thumb with its reasons listed |
