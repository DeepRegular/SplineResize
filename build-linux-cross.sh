#!/usr/bin/env bash
# Builds bin/<arch>/SplineResize.dll on Linux: clang targeting the MSVC ABI, with
# the MSVC SDK that cargo-xwin (or xwin) unpacks. MinGW cannot be used, because
# the AviSynth C++ interface relies on the MSVC ABI.
#   ./build-linux-cross.sh [x64|x86]     XWIN=<SDK folder> to use another SDK
# The x86 libraries are not in cargo-xwin's default cache. To fetch them:
#   XWIN_ARCH=x86 XWIN_CACHE_DIR=<dir> cargo xwin cache xwin   -> XWIN=<dir>/xwin
set -euo pipefail
cd "$(dirname "$0")"
XWIN="${XWIN:-$HOME/.cache/cargo-xwin/xwin}"
ARCH="${1:-x64}"
case "$ARCH" in
  x64) TARGET=x86_64-pc-windows-msvc LIB=x86_64 FLAGS=() ;;
  x86) TARGET=i686-pc-windows-msvc LIB=x86 FLAGS=(/clang:-msse2 /clang:-mfpmath=sse) ;;
  *) echo "usage: $0 [x64|x86]" >&2; exit 1 ;;
esac
mkdir -p "bin/$ARCH"
clang --driver-mode=cl --target=$TARGET -fuse-ld=lld \
  /nologo /std:c++17 /O2 /MT /EHsc /W4 /DNDEBUG "${FLAGS[@]}" /Iinclude/avisynth \
  /imsvc "$XWIN/crt/include" /imsvc "$XWIN/sdk/include/ucrt" \
  /imsvc "$XWIN/sdk/include/um" /imsvc "$XWIN/sdk/include/shared" \
  src/*.cpp /LD "/Febin/$ARCH/SplineResize.dll" \
  /link "/libpath:$XWIN/crt/lib/$LIB" "/libpath:$XWIN/sdk/lib/ucrt/$LIB" \
  "/libpath:$XWIN/sdk/lib/um/$LIB" /noimplib
rm -f ./*.obj
