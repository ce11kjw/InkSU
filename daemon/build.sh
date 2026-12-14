#!/bin/bash
set -e
NDK=/root/star/ndk
CC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android30-clang
OUT=${1:-/root/star/app/inksu/out}
mkdir -p "$OUT"
$CC -O2 -static -o "$OUT/inkd"  inkd.c
$CC -O2 -static -o "$OUT/inksu" inksu.c
ls -lh "$OUT/inkd" "$OUT/inksu"
