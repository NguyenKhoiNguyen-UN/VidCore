# Changelog
## 0.1.0 — initial source release candidate
- Independent C ABI and C++ RAII headers.
- Immutable non-destructive timeline, indexed overlap queries, atomic bulk insert,
  parameter keyframes, multiple layers, bounded preview worker.
- Reusable BGRA frame pool, runtime AVX2 audio mixing, CPU compositor,
  FFmpeg import/decode/resample/MP4 export, native D3D11 compositor and WASAPI
  shared-mode playback source.
- Windows-only GitHub Actions, pinned LGPL-intent FFmpeg build, portable SDK
  packaging, corresponding third-party source archive, tests and CLI.
- Portable synthetic core tests passed; native Windows build and media/GPU
  tests remain to be run. This is not yet a complete editor.
