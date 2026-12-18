`hello.apk` and `spin.apk` are original apps made for these tests. They contain no third-party code.

- `hello.apk`: text, resources and a tiny library, for reading and translating.
- `spin.apk`: draws with OpenGL ES through JNI, for the recompiler.

After editing `spin/`, run `sh build.sh /path/to/apktool.jar`. After editing `hello/`:

```
cd hello
clang --target=aarch64-linux-android24 -shared -fPIC -nostdlib -O1 -fuse-ld=lld -Wl,-z,max-page-size=16384 \
  -Wl,-soname,libhello.so -Wl,-s -Wl,--hash-style=gnu -Wl,--unresolved-symbols=ignore-all \
  -o lib/arm64-v8a/libhello.so native/hello.c
cd ..
java -jar apktool.jar b -o hello.apk hello
```
