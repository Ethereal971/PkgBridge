#!/usr/bin/env bash
# Compiles eboot.bin and lays out the package folder, then packs it when
# PKGTOOL is set (see pack.sh). Run tools/setup-sdk.sh first.
set -euo pipefail
cd "$(dirname "$0")"
ROOT=$(cd .. && pwd)
export OO_PS4_TOOLCHAIN=${OO_PS4_TOOLCHAIN:-$ROOT/build/sdk}
SDK=$OO_PS4_TOOLCHAIN JBC=$ROOT/build/src/libjbc OBJ=$ROOT/build/ps4
mkdir -p "$OBJ"; rm -f "$OBJ"/*.o

FLAGS="--target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -march=btver2 -isysroot $SDK -isystem $SDK/include"
for f in src/*.c; do
  clang $FLAGS -Wall -Wextra -Werror=implicit-function-declaration -Wno-unused-function -c "$f" -o "$OBJ/$(basename "$f" .c).o"
done
for f in jailbreak kernelrw utils; do clang $FLAGS -w -ffreestanding -c "$JBC/$f.c" -o "$OBJ/jbc_$f.o"; done

ld.lld -m elf_x86_64 -pie --script "$SDK/link.x" --eh-frame-hdr -L"$SDK/lib" "$OBJ"/*.o -o "$OBJ/pkgbridge.elf" \
  -lc -lkernel -lSceVideoOut -lScePad -lSceSysmodule -lSceSystemService -lSceUserService -lSceNet \
  -lSceUsbd -lSceBgft -lSceAppInstUtil "$SDK/lib/crt1.o"

STAGE=$ROOT/build/ps4-package
rm -rf "$STAGE"; mkdir -p "$STAGE/sce_sys/about" "$STAGE/sce_module"
"$SDK/bin/linux/create-fself" -in="$OBJ/pkgbridge.elf" -out="$OBJ/pkgbridge.oelf" --eboot "$STAGE/eboot.bin" --paid 0x3800000000000011
cp -r assets "$STAGE/assets"
cp sce_sys/icon0.png "$STAGE/sce_sys/"
cp "$SDK/src/modules/right/right.sprx" "$STAGE/sce_sys/about/"
cp "$SDK/src/modules/libc/libc.prx" "$SDK/src/modules/libSceFios2/libSceFios2.prx" "$STAGE/sce_module/"
echo "eboot.bin: $STAGE/eboot.bin"

if [ -n "${PKGTOOL:-}" ]; then ./pack.sh; else echo "PKGTOOL not set: skipping the .pkg step"; fi
