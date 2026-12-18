# The recompiler

`kalagas web lift` takes an app's ARM64 library (`.so`) and turns its machine code into C. Emscripten then compiles that C to WebAssembly, so the game's own code runs in a browser. This is called static recompilation. The recompiler is written in Rust and lives in [`rust/`](../rust).

```
kalagas web lift game.apk --scan        # how much of each library can be lifted
kalagas web lift game.apk -o web        # write a port
cd web
emcmake cmake -B build && cmake --build build -j4
kalagas web serve site
```

You need [Rust](https://rustup.rs) and Emscripten. The recompiler builds itself the first time.

## What you get

| Path in the port | What it is |
| --- | --- |
| `lifted/` | The library as C, its memory image, and tables. Generated |
| `runtime/` | Loading, the C library, OpenGL ES 3, EGL, assets, logs and JNI for lifted code |
| `src/jni_lifted.c` | Every native method as an ordinary C function |
| `src/hooks.c` | Which methods the page calls to start, resize, draw and touch. Guessed from their names, so check it |
| `index.html` | Where you write the Java side, in JavaScript |

Open the page with `?debug`. Missing Java methods and missing imports are named once each in the log. Work through that list.

## How well it works

- **Instructions**: 446 kinds of ARM64 instruction match an emulator exactly. The check uses about 13,000 random encodings per run with 12 register states each, and was run with three seeds.
- **Programs**: a test program gives the same output at `-O0`, `-O1`, `-O2`, `-O3`, `-Os` and `-Oz`.
- **Real libraries**: of 26 ARM64 libraries taken from the Pillow and NumPy packages, 23 are covered completely, among them FreeType, HarfBuzz, libjpeg, libwebp and zstd. The other three include code for optional CPU features such as SVE.
- **Real use**: lifted libwebp decodes a picture to exactly the same pixels as the normal library, and lifted zstd round-trips data, both natively and as WebAssembly.
- **Speed**: that 1280x720 picture takes 119 ms as WebAssembly in Node.js, 42 ms lifted natively, and 21 ms with Pillow's own library.
- **Android**: the `spin.apk` test app runs in Chrome from its unmodified library, with OpenGL, assets, touch, and Java calls both ways.

- **Big-game features**: one C++ program uses threads, locks, exceptions, `setjmp`, thread-local data, two libraries and a collector that stops threads with signals. Lifted, it prints the same as a normal build, natively and as WebAssembly.
- **In a browser**: a test game with its own render thread, eight more threads every frame, exceptions and a library found by name draws correctly in Chrome.

No commercial game has been tried yet. Expect to find gaps.

## Big games

Large engines need more than translated code. This is how each part works:

| | |
| --- | --- |
| Several libraries | `web lift` starts from the library with the native methods, or Unity's `libmain.so`, and adds every library that it links to or names. Add others with `--lib`, once for each |
| Threads | Real ones, in web workers. The generated page turns on the isolation they need. `KALAGAS_POOL` in CMake (16) is how many can run at once; the log says so when a game wants more |
| Drawing and Java calls from other threads | Passed to the page's main thread one at a time. Correct, but slow for thousands of calls a frame |
| C++ exceptions | The game's own unwinder runs, lifted like the rest. Works with `libc++_shared.so` or a C++ runtime inside the library |
| Signals between threads | Delivered at calls, in loops and while sleeping. Garbage collectors such as Unity's stop the world this way |
| `dlopen`, `dlsym`, `eglGetProcAddress` | Find lifted libraries and every bridge |
| Files and memory maps | Work on Emscripten's file system. Network sockets report that the device is offline |
| Memory | `KALAGAS_MEMORY` in CMake (1GB). iPads close tabs that go much higher |

```
emcmake cmake -B build -DKALAGAS_POOL=24 -DKALAGAS_MEMORY=2GB
```

**Unity**: the pieces that `libil2cpp.so` and `libunity.so` need are here, but no Unity game has been run. Expect work on the Java side, which is large in Unity, and on sound.

**Build time** grows with the code: about 1,000 ARM instructions a second for each processor core in our tests. A library with ten million instructions would take a few hours on one core, so use `-j` and a computer with many.

## What it cannot do yet

| | What happens |
| --- | --- |
| OpenSL ES, AAudio | Sound start-up reports "not supported", so games go on silently |
| 32-bit ARM, x86 | Not supported |
| SVE and other optional CPU features | Reported as absent. The code is rarely reached |
| Calling code made at run time | Not possible |
| `pthread_cancel`, exceptions that cross ordinary C code such as `qsort` | Not supported |
| Initial-exec thread-local data | Reported when lifting. Libraries loaded by `System.loadLibrary` rarely use it |

Floating-point multiply-add is fused on ARM and not in WebAssembly. Lifted code goes through double precision, so `float` results nearly always match and `double` results can differ in the last bit. Compile with `-DKL_EXACT_FMA` for exact results at a large cost in speed.

## How it works

1. Read the ELF: segments, relocations (including Android's packed and RELR forms), symbols and unwind tables.
2. Find functions from unwind data, symbols, calls and pointers in data.
3. Translate each instruction to C. Registers become local variables, so the C compiler can optimise across instructions. Around calls, only the ones that changed or are needed again move to and from the shared state.
4. Branches become `goto`. Jump tables become a `switch` over the function's addresses.
5. Imports go to small bridges, listed in `rust/src/bridges.txt`. Pointers stay 64 bits wide in the game's memory and are shortened only when used.

## Related work

[elfconv](https://github.com/yomaytk/elfconv) converts whole ARM64 Linux programs to WebAssembly through LLVM. [androidrecomp](https://github.com/sp00nznet/androidrecomp) lifts ARM64 Android engines into desktop programs, and [a fork of it](https://github.com/lmaogoodcodenotreally/androidrecomp) adds threads, C++ exceptions, a fuller OpenGL layer, and code for Unity IL2CPP games. Neither has a browser target. [N64Recomp](https://github.com/N64Recomp/N64Recomp) does static recompilation for Nintendo 64 games. Kalagas aims at Android libraries, which need JNI, assets and OpenGL ES around them.

## Working on it

```
cd rust && cargo build --release
python tests/lift/check_instructions.py --show-missing
python -m unittest tests/test_lift.py
```

To add an import, add a line to `scripts/make_bridges.py`, or a function to `kl_libc.c`, `kl_posix.c` or `kl_threads.c` if it has callbacks or unusual arguments. Then run the script.
