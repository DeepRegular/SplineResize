# SplineResize v0.4（AviSynth+ 対応版、x64 / x86）

[English](#english)

Wilbert Dijkhof 氏の SplineResize v0.2 を AviSynth+（64bit / 32bit）で動くようにしたものです。原作者による版ではありません。

[Releases](https://github.com/DeepRegular/SplineResize/releases) の zip を展開し、64bit の AviSynth+ では `x64/SplineResize.dll` を `plugins64+` に、32bit では `x86/SplineResize.dll` を `plugins+` に入れるか、`LoadPlugin` で読み込んで使います。
Visual C++ ランタイムは要りません。

関数と引数は v0.2 と同じです。

```
Spline100Resize(clip, width, height [, src_left, src_top, src_width, src_height])
Spline144Resize(clip, width, height [, src_left, src_top, src_width, src_height])
SplineResize(clip, width, height [, src_left, src_top, src_width, src_height, taps=4])
```

`taps` は 1〜100 です。カーネルの説明は `splineresize.htm` にあります。

## v0.2 からの変更点

- MMX のインラインアセンブラと SoftWire を、組み込み関数による SSE2・SSE4.1・AVX・AVX2＋FMA3 の処理に置き換えました。CPU に合わせて自動で選びます。配布している 32bit 版の DLL は v0.3 のままで、SSE2 だけを使います。
- AviSynth+ 3.7.6 の色空間すべてに対応しました。YUV / YUVA（4:2:0、4:2:2、4:4:4、4:4:0、4:1:1、4:1:0）、Y、YA、平面 RGB(A) は 8〜16bit と 32bit float、ほかに RGB24/32/48/64 と YUY2 です。
- AviSynth+ のマルチスレッド（MT_NICE_FILTER）とフレームプロパティに対応しました。
- 元の画像がカーネルの幅より小さいとき、画像の外を読まないようにしました。

## v0.2 の DLL と出力が変わるところ

- **Spline100Resize / Spline144Resize**: 配布されていた 32bit DLL では、カーネルがそれぞれ 2 点・4 点で切れていました（ソースは正しく、DLL だけの不具合です）。本来の 10 点・12 点で計算するので、絵が変わります。
- **SplineResize**: 8bit では同じ出力です。ただし `src_left=3.3` のような小数は倍精度で受け取るので、ごく一部の画素が 1 だけ変わることがあります。
- RGB24 / RGB32 の横方向は、v0.2 と同じく端数を切り捨てます（他の形式は四捨五入）。

AVX2 と FMA3 のある CPU では、10bit 以上と float の計算に FMA を使います。丸めが 1 回減るため、ほかの CPU と比べて整数ではごく一部の画素が 1 だけ、float では最後の桁が変わることがあります。8bit の出力はどの CPU でも同じです。

色差の位置は v0.2 と同じく、輝度の中央にあるものとして扱います。

## ビルド

Visual Studio 2017 以降:

```
cmake -B build -A x64
cmake --build build --config Release
```

32bit 版は `-A x64` を `-A Win32` に変えます。

どちらも DLL は `build/Release/` にできます。

Linux からは `build-linux-cross.sh x64` または `build-linux-cross.sh x86` を使います（clang と、cargo-xwin が取得した MSVC SDK が必要。x86 用の取得方法はスクリプトの先頭にあります）。DLL は `bin/` にできます。
AviSynth の C++ インターフェースは MSVC の ABI が前提なので、MinGW ではビルドできません。

ソースは `src/`、AviSynth+ 3.7.6 のヘッダは `include/avisynth/` にあります。

ライセンスは GPL v2 以降です（`COPYING.txt`）。

## English

Wilbert Dijkhof's SplineResize v0.2, ported to 64-bit and 32-bit AviSynth+. This is not a release by the original author.

Unpack the zip from [Releases](https://github.com/DeepRegular/SplineResize/releases), then put `x64/SplineResize.dll` in `plugins64+`, or `x86/SplineResize.dll` in `plugins+` for 32-bit AviSynth+. No Visual C++ runtime is needed. The functions and arguments are the same as in v0.2 (see above).

- Intrinsics replace the MMX inline assembly and SoftWire. SSE2, SSE4.1, AVX or AVX2 with FMA3 is picked to suit the CPU. The 32-bit DLL in the release is still the one from v0.3, which only uses SSE2.
- With AVX2 and FMA3, a few pixels may differ by 1 from other CPUs at 10 bits and above, and float may differ in the last digit. 8-bit output is the same on every CPU.
- Every color space of AviSynth+ 3.7.6 is supported, at 8 to 16 bits and 32-bit float.
- Multithreading (MT_NICE_FILTER) and frame properties are supported.
- `Spline100Resize` and `Spline144Resize` look different from the v0.2 DLL. That DLL cut their kernels down to 2 and 4 points, although its source was correct; the full 10 and 12 points are used now.
- `SplineResize` gives the same 8-bit output as v0.2. With fractional crop values such as 3.3, a few pixels may differ by 1.

To build it, use the CMake commands above, or `build-linux-cross.sh` on Linux. MinGW does not work, because the AviSynth C++ interface relies on the MSVC ABI.

License: GPL v2 or later (`COPYING.txt`).
