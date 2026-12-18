# Kalagas

Take an Android app apart, understand it, translate it, rebuild it, or port it to the web. Made to be used by people and by AI agents.

Kalagas works out what an app was made with, picks the right open-source tools for it, runs them, and tells you what came out and what to do next. Several parts are built in: translation checks, a JNI map, a portability report, browser tests, and a Rust recompiler that can run an Android library's own ARM64 code in a browser.

## Try it

You need Python 3.10 or newer. Java 11 or newer is needed to decompile and rebuild.

```
git clone https://github.com/4Sakens/Kalagas
cd Kalagas
python -m kalagas identify game.apk
python -m kalagas plan game.apk
```

Those two need nothing else installed. Then:

```
python -m kalagas tools install --core
python -m kalagas decompile game.apk -o work
```

Open `work/REPORT.md` to see the result. `pip install .` gives you a plain `kalagas` command.

## What it does

| You want to | Command |
| --- | --- |
| Know the engine, versions and protection | `kalagas identify APP` |
| Get a plan with honest difficulty | `kalagas plan APP` |
| Score how portable it is | `kalagas report APP -o report.html` |
| See what changed between two builds | `kalagas compare OLD NEW` |
| Decompile everything that fits | `kalagas decompile APP -o work` |
| Map Java to native functions | `kalagas jni APP` |
| Translate the text safely | `kalagas strings export`, `check`, `apply` |
| Export or translate Unity assets | `kalagas unity export`, `text`, `apply` |
| Make an installable APK | `kalagas build work/apktool -o rebuilt.apk` |
| **Port it to the web (optional)** | `kalagas web scaffold APP -o web` |
| **Run its native code in a browser (experimental)** | `kalagas web lift APP -o web` |
| Check your computer | `kalagas doctor` |

It opens APK, XAPK, APKS and APKM files. For AAB files it can identify the engine; convert them with bundletool to decompile.

It recognises Unity, Unreal, Godot, GameMaker, Cocos, libGDX, Defold, Flutter, React Native, RPG Maker, Construct, Cordova, AIR, LÖVE, Ren'Py, Solar2D, Xamarin, plain native and plain Java apps.

## Web ports

`kalagas web scaffold` creates a starter that fits the engine:

- **HTML5 games**: copied out and patched, ready to open
- **Native C or C++**: an Emscripten project that builds straight away, with Android log, assets and JNI replacements, touch, saves, and a stub with the exact signature of every native method
- **Unity, Godot, libGDX, Java**: the build files and settings for that route

The page runtime unlocks sound, shows errors on screen for devices with no console (add `?debug`), and lets a keyboard drive touch-only games. `web audit` finds what will break on GitHub Pages or an iPad, and `web split` gets files past GitHub's 100 MB limit.

A browser cannot run an APK or a `.so` file directly. Native games need their code lifted or rebuilt, and Unity IL2CPP games come back without most method bodies. `kalagas plan` tells you which case you have. See [docs/WEBPORT.md](docs/WEBPORT.md).

### The recompiler

`kalagas web lift` translates an app's ARM64 `.so` into C, and Emscripten turns that into WebAssembly. A small OpenGL test app runs in Chrome this way from its unmodified library, and so do real libraries such as libwebp and zstd. It handles what big games use: threads, C++ exceptions, several libraries, and drawing from other threads. A test game with all of those runs in Chrome. No commercial or Unity game has been tried, and sound through OpenSL ES does not work yet. [docs/LIFT.md](docs/LIFT.md) has the details and the numbers.

### Check and publish

`web test` opens the build in a real browser and reports errors, speed and memory. `web optimize` makes a smaller copy. `web deploy` writes the GitHub Pages files.

## With an AI agent

- **Claude Code**: `/plugin marketplace add 4Sakens/Kalagas`, then `/plugin install kalagas@kalagas`. Opening this folder also works.
- **Any MCP client**: run `python -m kalagas mcp --root FOLDER`. The agent can only touch that folder, and cannot install tools.
- **Anything else**: point it at [AGENTS.md](AGENTS.md).

There are seven skills in [`skills/`](skills), from first look to web port.

## Tools it stands on

Kalagas drives or recommends AssetRipper, UnityPy, Cpp2IL, Il2CppInspectorRedux, JADX, Apktool, APKEditor, Ghidra, Godot RE Tools, UndertaleModTool, TeaVM, Emscripten and others. [docs/TOOLS.md](docs/TOOLS.md) lists all of them with licences and current status. None are copied into this repository. Downloads are pinned versions from each project's own releases, and a file that changes after its first download is refused.

## Status

Version 0.3. [docs/STATUS.md](docs/STATUS.md) says what has been tested and what has not, and [docs/FEATURES.md](docs/FEATURES.md) lists every feature.

## Use it fairly

Use it on apps you made, have permission to change, or may lawfully study where you live. Kalagas does not remove copy protection, licence checks or payments. Publishing someone else's game or assets needs their permission, so keep extracted files out of public repositories.

MIT licence for the code here. Each tool keeps its own.
