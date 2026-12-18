# Porting to the web

## Why there is no one-click button

An APK holds code for Android's Java runtime and machine code for ARM processors. Browsers run neither. Every port gets the code into a web form, by one of three routes:

1. **It already is web code.** Cordova, Construct, RPG Maker and similar games. Copy it out and fix paths.
2. **The engine can export to web.** Godot, Unity, LÖVE, Ren'Py, libGDX. Recover the project, then build it again.
3. **The code must be rebuilt.** Native C and C++. Either the [recompiler](LIFT.md) translates the ARM64 library as it is, or you decompile it, write it again, and compile with Emscripten.

TeaVM, CheerpJ and JWebAssembly run ordinary Java, but none provides the `android.*` classes that apps depend on. [ANDROID.md](ANDROID.md) lists what to use instead.

## The native starter

`kalagas web scaffold APP -o web --route native` gives you:

| File | What it does |
| --- | --- |
| `src/main.c` | Window, frame loop, touch, mouse, saves in `/save` |
| `src/hooks.c` | The place to connect the game: start, resize, frame, touch |
| `src/kalagas_jni.c`, `include/jni.h` | The JNI calls games commonly use, in C and C++ syntax. Java calls go to JavaScript |
| `src/android_shim.c` | Android log, asset manager and system properties |
| `src/jni_exports.c` | A stub for every native method in this app, with its exact signature |
| `index.html`, `kalagas-runtime.js`, `kalagas-sw.js` | The page |

Write the Java side in `index.html`:

```js
java: {
  "com/example/Game.vibrate(I)V": (self, ms) => navigator.vibrate?.(ms),
  "com/example/Game.getLanguage()Ljava/lang/String;": () => navigator.language,
}
```

Strings arrive as strings, objects as numbers you can hand back. A thrown error becomes a Java exception. A missing method returns zero and is named once in the log.

The bridge works at source level and on the main thread. It does not load `.so` files, and it has no class hierarchy, so `IsInstanceOf` only knows the exact class and `Object`.

## Page settings

```html
<script>window.KALAGAS = { isolate: false, chunks: false, keys: { Space: [0.9, 0.8] } };</script>
```

- `isolate`: turns on threads on hosts that cannot send COOP and COEP headers. The page reloads once on the first visit.
- `chunks`: set by `kalagas web split`.
- `keys`: a key that touches a spot, as fractions of the canvas width and height.

## Hosts

| | Largest file | Custom headers |
| --- | --- | --- |
| GitHub Pages | 100 MB in git, 1 GB for the site | no, use `isolate: true` |
| Netlify | check your plan | yes, in a `_headers` file |
| itch.io | check its current limits | an option on the game page |

`kalagas web serve --no-isolation` behaves like GitHub Pages, so test with it before you publish there.

## iPad

- Safari's engine runs every page, whichever browser app is used in most regions. Test there, not only on a computer.
- A tab that uses too much memory is closed without an error. The starter caps memory at 1 GB.
- PVRTC, ETC and ASTC textures may work, depending on the device. DDS does not.
- The address `?debug` puts the full log on the page.

## Check and publish

```
kalagas web test web/site --device ipad -o result     # errors, speed, memory, picture
kalagas web optimize web/site -o smaller --m4a        # smaller pictures, sound and code
kalagas web deploy web/site                           # writes a GitHub Pages workflow
```

`web test --script steps.json` plays a fixed sequence, for example `[{"tap": [0.5, 0.8]}, {"wait": 2}, {"expect": "Module.calledRun"}]`. Positions are fractions of the window. Add `--baseline result/screen.png` later to catch visual changes. The iPad setting copies the screen size and touch, not Safari or the hardware.
