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
CL=(clang --driver-mode=cl --target=$TARGET
  /nologo /std:c++17 /O2 /MT /EHsc /W4 /DNDEBUG /clang:-ffp-contract=off "${FLAGS[@]}" /Iinclude/avisynth
  /imsvc "$XWIN/crt/include" /imsvc "$XWIN/sdk/include/ucrt"
  /imsvc "$XWIN/sdk/include/um" /imsvc "$XWIN/sdk/include/shared")
# The loops once for each instruction set, see resample_simd.inl.
"${CL[@]}" /clang:-msse4.1 /c src/resample_sse41.cpp /Foresample_sse41.obj
"${CL[@]}" /clang:-mavx /c src/resample_avx.cpp /Foresample_avx.obj
"${CL[@]}" /clang:-mavx2 /clang:-mfma /c src/resample_avx2.cpp /Foresample_avx2.obj
"${CL[@]}" -fuse-ld=lld src/kernel.cpp src/plugin.cpp src/resample.cpp resample_{sse41,avx,avx2}.obj \
  /LD "/Febin/$ARCH/SplineResize.dll" \
  /link "/libpath:$XWIN/crt/lib/$LIB" "/libpath:$XWIN/sdk/lib/ucrt/$LIB" \
  "/libpath:$XWIN/sdk/lib/um/$LIB" /noimplib
[ -n "${KEEP_OBJ:-}" ] || rm -f ./*.obj
