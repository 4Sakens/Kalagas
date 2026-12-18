#!/bin/sh
# Rebuild spin.apk. Needs clang, lld, the JDK's jni.h, Emscripten's GLES headers and apktool.jar (first argument).
set -e
cd "$(dirname "$0")"
jdk=$(dirname "$(find /usr/lib/jvm/*/include -name jni.h | head -1)")
mkdir -p /tmp/spin-inc && cp -r /usr/share/emscripten/system/include/GLES2 /usr/share/emscripten/system/include/KHR /tmp/spin-inc/
mkdir -p /tmp/spin-inc/android && cp ../../kalagas/templates/native/include/android/*.h /tmp/spin-inc/android/
clang++ --target=aarch64-linux-android24 -std=c++17 -O2 -fPIC -shared -nostdlib -fno-exceptions -fno-rtti -funwind-tables -fuse-ld=lld \
  -I/tmp/spin-inc -I"$jdk" -I"$jdk/linux" -isystem /usr/aarch64-linux-gnu/include -Wl,-z,max-page-size=16384 -Wl,-soname,libspin.so -Wl,-s \
  -Wl,--pack-dyn-relocs=android+relr -Wl,--unresolved-symbols=ignore-all -o spin/lib/arm64-v8a/libspin.so spin/native/spin.cpp
java -jar "$1" b -o spin.apk spin
rm -rf spin/build spin/dist
