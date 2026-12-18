`hello.apk` is an original app made for these tests. It contains no third-party code.

Rebuild it after editing `hello/`:

```
cd hello
clang --target=aarch64-linux-android24 -shared -fPIC -nostdlib -O1 -fuse-ld=lld -Wl,-z,max-page-size=16384 \
  -Wl,-soname,libhello.so -Wl,-s -Wl,--hash-style=gnu -Wl,--unresolved-symbols=ignore-all \
  -o lib/arm64-v8a/libhello.so native/hello.c
cd ..
java -jar apktool.jar b -o hello.apk hello
```
