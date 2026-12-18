---
name: kalagas-webport
description: Port an Android game or app to the browser, including iPad. Picks a realistic route per engine, creates a starter, and checks the build. Use when someone wants an APK playable on a website.
---

# Port to the web

A browser cannot run an APK or a `.so` file. Every route gets the code running again in web form. Say which route applies, and its difficulty, before starting.

| Engine | Route | Difficulty |
| --- | --- | --- |
| HTML5, Cordova, Construct, RPG Maker | `html5`: copy and patch | easy |
| LÖVE | love.js | easy |
| Godot (GDScript) | `godot`: recover, then export | moderate |
| Flash / AIR | `flash`: Ruffle | moderate |
| libGDX | `libgdx`: gdx-teavm | a real project |
| Unity Mono | `unity`: recover, then build | a real project |
| Unity IL2CPP | `unity`, with code rewritten | hard |
| Java or Kotlin app | `java`: TeaVM for logic, new screens | hard |
| C or C++ | `web lift`: recompile the library as it is, or `native`: rebuild by hand | hard |

```
python -m kalagas web symbols APP          # native code only
python -m kalagas web scaffold APP -o web
#   follow web/PORTING.md
python -m kalagas web serve web            # or web/site for native
python -m kalagas web audit web
```

Run `python -m kalagas report APP` first when the person asks whether a port is worth trying. It lists the Android features to replace.

## Work in this order

1. Get the starter running unchanged. Do not add game code to something that does not start.
2. Show one real frame or screen.
3. Input, then sound, then saves, then speed.
4. Keep a running version at every step, and commit it.

## Lifting a native library

1. `python -m kalagas web lift APP --scan`. Good signs: coverage near 100%, few missing imports.
2. `python -m kalagas web lift APP -o web`, then build it as the command says.
3. Check `src/hooks.c`. The connections are guesses from method names.
4. Open the page with `?debug` and fix what the log names, one thing at a time: Java methods in `index.html`, then missing imports.
5. Threads, C++ exceptions and several libraries work. For a freeze, read the log first: it says when `KALAGAS_POOL` is too small. `docs/LIFT.md` has a section on big games and lists the limits. No Unity game has been tried.

## Rebuilding by hand

- `src/main.c` replaces the Activity: window, loop, touch, saves. Connect the game in `src/hooks.c`.
- `include/jni.h` and `src/kalagas_jni.c` let game code call Java. Each missing Java method is named once in the log; write it in `Module.java` in `index.html`.
- `src/jni_exports.c` has a stub for every native method. Replace stubs one at a time.
- Replace OpenSL ES audio with OpenAL. Remove crash reporters, ads and analytics.

## iPad and GitHub Pages

- Add `?debug` to the address to see the log on the page.
- Sound starts after the first touch. The runtime handles this.
- Keep memory under 1 GB and the first download small.
- GitHub refuses files over 100 MB: run `web split`. Use relative paths only.
- Threads need isolation headers, which Pages cannot send. Set `isolate: true` to let the service worker add them. Build without threads if you can.
- Test on the real device. A desktop browser hides memory and audio problems.

Run `python -m kalagas web test SITE -o result` and look at `result/screen.png` yourself. `web optimize` and `web deploy` come last.

Finish the checklist in `PORTING.md` before calling the port done. Say what you could not test.
