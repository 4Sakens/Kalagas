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

- **Instructions**: 442 kinds of ARM64 instruction match an emulator exactly. The check uses about 13,000 random encodings per run with 12 register states each, and was run with three seeds.
- **Programs**: a test program gives the same output at `-O0`, `-O1`, `-O2`, `-O3`, `-Os` and `-Oz`.
- **Real libraries**: of 26 ARM64 libraries taken from the Pillow and NumPy packages, 23 are covered completely, among them FreeType, HarfBuzz, libjpeg, libwebp and zstd. The other three include code for optional CPU features such as SVE.
- **Real use**: lifted libwebp decodes a picture to exactly the same pixels as the normal library, and lifted zstd round-trips data, both natively and as WebAssembly.
- **Speed**: that 1280x720 picture takes 119 ms as WebAssembly in Node.js, 42 ms lifted natively, and 21 ms with Pillow's own library.
- **Android**: the `spin.apk` test app runs in Chrome from its unmodified library, with OpenGL, assets, touch, and Java calls both ways.

No commercial game has been tried yet. Expect to find gaps.

## What it cannot do yet

| | What happens |
| --- | --- |
| Threads | `pthread_create` reports failure. Waiting for a thread stops the game |
| C++ exceptions, `setjmp` | The game stops with a message when one is used |
| Several libraries at once | Only one is lifted. A game that needs `libc++_shared.so` will list its functions as missing |
| OpenSL ES, AAudio | Sound start-up reports "not supported", so games go on silently |
| 32-bit ARM, x86 | Not supported |
| SVE and other optional CPU features | Reported as absent. The code is rarely reached |
| Calling code made at run time | Not possible |

Large libraries make large C files. Unity's `libil2cpp.so` plus `libunity.so` is out of reach for this recompiler for now, because it needs threads and two libraries. That is a limit of this tool, not of the method: the projects below go further.

Floating-point multiply-add is fused on ARM and not in WebAssembly. Lifted code goes through double precision, so `float` results nearly always match and `double` results can differ in the last bit. Compile with `-DKL_EXACT_FMA` for exact results at a large cost in speed.

## How it works

1. Read the ELF: segments, relocations (including Android's packed and RELR forms), symbols and unwind tables.
2. Find functions from unwind data, symbols, calls and pointers in data.
3. Translate each instruction to C. Registers become local variables, so the C compiler can optimise across instructions.
4. Branches become `goto`. Jump tables become a `switch` over the function's addresses.
5. Imports go to small bridges, listed in `rust/src/bridges.txt`. Pointers stay 64 bits wide in the game's memory and are shortened only when used.

## Related work

[elfconv](https://github.com/yomaytk/elfconv) converts whole ARM64 Linux programs to WebAssembly through LLVM. [androidrecomp](https://github.com/sp00nznet/androidrecomp) lifts ARM64 Android engines into desktop programs, and [a fork of it](https://github.com/lmaogoodcodenotreally/androidrecomp) adds threads, C++ exceptions, a fuller OpenGL layer, and code for Unity IL2CPP games. Neither has a browser target. For a large game, look at those first. [N64Recomp](https://github.com/N64Recomp/N64Recomp) does static recompilation for Nintendo 64 games. Kalagas aims at Android libraries, which need JNI, assets and OpenGL ES around them.

## Working on it

```
cd rust && cargo build --release
python tests/lift/check_instructions.py --show-missing
python -m unittest tests/test_lift.py
```

To add an import, add a line to `scripts/make_bridges.py`, or a function to `kl_libc.c` if it has callbacks or unusual arguments. Then run the script.
