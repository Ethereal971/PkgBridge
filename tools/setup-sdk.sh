#!/usr/bin/env bash
# Builds the open-source PS4 SDK (OpenOrbis) from pinned sources into build/sdk.
# Needs: git, clang, lld, llvm, gcc, make, go, python3.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$ROOT/build/src SDK=$ROOT/build/sdk
[ -f "$SDK/.ready" ] && { echo "SDK already built: $SDK"; exit 0; }
rm -rf "$SDK"; mkdir -p "$SRC"

fetch() { # repo commit dir
  local d=$SRC/$3
  [ -d "$d/.git" ] || git init -q "$d"
  git -C "$d" fetch -q --depth 1 "https://github.com/$1" "$2"
  git -C "$d" checkout -q -f FETCH_HEAD
}
fetch OpenOrbis/OpenOrbis-PS4-Toolchain 0a1aaf9dd4a92695538bdeb09fb056d06dd11725 toolchain
fetch OpenOrbis/musl          2b0bb8ce2fa64ac255cb656785729d159a5f074c musl
fetch OpenOrbis/create-fself  f2da6229684ce320f673c06fceac9c218f621788 create-fself
fetch OpenOrbis/create-gp4    bf8e66e9e9bdd92e41e1697893bc8098a151fa24 create-gp4
fetch OpenOrbis/orbis-lib-gen 8443a656ba40a6c6212ac2e03164019d78268131 orbis-lib-gen
fetch idc/ps4libdoc           62d172c83a819234a8bf61a89c10ae781669a67b ps4libdoc
fetch sleirsgoevy/ps4-libjbc  4dd18714fa7af7e15813d6a11537b60bb8c6f79c libjbc

mkdir -p "$SDK/bin/linux"
cp -r "$SRC/toolchain/." "$SDK"
rm -rf "$SDK/.git"

echo "== C library"
( cd "$SRC/musl"
  ./configure --target=x86_64-scei-ps4 --disable-shared CC=clang \
    CFLAGS="-fPIC -DPS4 -D_LIBUNWIND_IS_BAREMETAL=1" --prefix="$SRC/musl-out" >/dev/null
  make -j"$(nproc)" >/dev/null 2>&1 && make install >/dev/null )
cp -r "$SRC/musl-out/include/." "$SDK/include"
cp -r "$SRC/musl-out/lib/." "$SDK/lib"

echo "== tools"
( cd "$SRC/create-fself/cmd/create-fself" && go build -modfile=go-linux.mod -o "$SDK/bin/linux/create-fself" )
( cd "$SRC/create-gp4/cmd/create-gp4" && go build -o "$SDK/bin/linux/create-gp4" )

echo "== system library stubs"
( cd "$SRC/orbis-lib-gen"
  python3 generate.py "$SRC/ps4libdoc/system/common/lib" >/dev/null
  python3 gen_makefile.py >/dev/null
  make -C build -j"$(nproc)" >/dev/null 2>&1
  rm -f build/out/libc.so
  cp build/out/* "$SDK/lib" )

echo "== modules every package carries"
clang "$SDK/src/crt/crtlib.c" -fPIC -c -o "$SDK/lib/crtlib.o"
export OO_PS4_TOOLCHAIN=$SDK
for m in libc libSceFios2 right; do make -C "$SDK/src/modules/$m" >/dev/null; done

touch "$SDK/.ready"
echo "SDK ready: $SDK"
