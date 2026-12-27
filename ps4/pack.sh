#!/usr/bin/env bash
# Packs build/ps4-package into dist/PkgBridge-PS4.pkg. PKGTOOL must point at
# LibOrbisPkg's PkgTool.Core, which needs OpenSSL 1.1 (Ubuntu 20.04 has it).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SDK=${OO_PS4_TOOLCHAIN:-$ROOT/build/sdk} CID=IV0000-PKGB00001_00-PKGBRIDGE0000000
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
cd "$ROOT/build/ps4-package"
sfo() { "$PKGTOOL" sfo_setentry sce_sys/param.sfo "$1" --type "$2" --maxsize "$3" --value "$4"; }
"$PKGTOOL" sfo_new sce_sys/param.sfo
sfo APP_TYPE Integer 4 1
sfo APP_VER Utf8 8 01.00
sfo ATTRIBUTE Integer 4 0
sfo CATEGORY Utf8 4 gd
sfo CONTENT_ID Utf8 48 "$CID"
sfo DOWNLOAD_DATA_SIZE Integer 4 0
sfo SYSTEM_VER Integer 4 0
sfo TITLE Utf8 128 PkgBridge
sfo TITLE_ID Utf8 12 PKGB00001
sfo VERSION Utf8 8 01.00
"$SDK/bin/linux/create-gp4" -out pkg.gp4 --content-id="$CID" \
  --files "$(find eboot.bin sce_sys sce_module assets -type f | sort | tr '\n' ' ' | sed 's/ $//')"
"$PKGTOOL" pkg_build pkg.gp4 .
mkdir -p "$ROOT/dist"
mv "$CID.pkg" "$ROOT/dist/PkgBridge-PS4.pkg"
echo "Package: $ROOT/dist/PkgBridge-PS4.pkg"
