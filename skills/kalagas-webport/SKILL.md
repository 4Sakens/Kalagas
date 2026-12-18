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
| C or C++ | `native`: rebuild with Emscripten | very hard |

```
python -m kalagas web symbols APP          # native code only
python -m kalagas web scaffold APP -o web
#   follow web/PORTING.md
python -m kalagas web serve web            # or web/site for native
python -m kalagas web audit web
```

## Work in this order

1. Get the starter running unchanged. Do not add game code to something that does not start.
2. Show one real frame or screen.
3. Input, then sound, then saves, then speed.
4. Keep a running version at every step, and commit it.

## Native route

- `src/main.c` replaces the Activity: window, loop, touch, saves.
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

Finish the checklist in `PORTING.md` before calling the port done. Say what you could not test.
