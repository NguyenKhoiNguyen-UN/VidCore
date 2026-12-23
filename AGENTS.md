# VidCore — project contract

## Product
- VidCore is a standalone native C++20 multimedia engine, not VidUI, VidEditX,
  a WebView, or an executable wrapper around ffmpeg. It has separate source,
  C ABI SDK, DLL, manifest, versions and GitHub Actions. No Lite/Pro variants.
- Primary target: Acer Aspire A315-51, Core i3-7020U (2C/4T), HD Graphics 620,
  shared RAM (plan for 4 GB and scale to 12 GB), Windows x64 1366x768. Do not
  claim actual target performance without a recorded test on that laptop.
- Normal build: Windows 2022 runner, VS 2022, CMake Release x64. Portable
  runtime must include DLL dependencies and permitted app-local CRT files.
  End users must not need an SDK, package manager or separate FFmpeg install;
  compatible Windows OS/graphics/audio drivers remain prerequisites.
- Keep GPL/nonfree components disabled in default FFmpeg dependency build.
  Supply accurate dependency notices and corresponding source/recipes;
  project owner must decide distribution terms before a public release.

## Architecture and constraints
- C ABI v1: opaque handles, fixed-width types, explicit struct_size, ownership
  stays in producing DLL, no exceptions cross ABI. Add fields/functions only
  at the tail with size negotiation, bump ABI for incompatible changes.
- All media/timeline times are signed int64 microseconds, frame rates rational;
  audio uses 48k stereo float sample index for sample-accurate mix ranges.
- Timeline snapshots immutable to renderer/audio/export workers. Clip index
  must handle dense tracks, overlapping intervals; bulk edits atomic.
- Bounded latest-wins preview requests; do not block UI on codecs or GPU.
  Export may be blocking on a host worker with progress/cancellation.
- Direct3D 11 baseline, no mandatory GPU vendors. Hardware decode/encode
  capability must be tested per stream, CPU fallback where available.
  Current implementation uses staging and BGRA transfers; do not claim zero
  copy, external texture import, HDR or exact hardware acceleration before
  implementation and testing. Future host bridge must not link VidUI.
- AVX2 kernel only runtime dispatched, compiled in separate translation unit;
  scalar fallback must be valid on CPUs not supporting it. Never globally
  compile baseline with AVX2.
- Reuse bounded frame storage and readers; cache bytes is a retained-free
  storage budget, not total application memory. Include decoder surfaces,
  snapshots and host-held frames in profiling. Do not invent benchmark data.
- WASAPI event consumer only consumes preallocated SPSC ring; producer handles
  decoding/mixing. Preserve clock, cancellation, stop/join and underrun logic.
- Treat media as untrusted input; local regular files only, restrict demux/
  protocols, check sizes and timestamps; no network or untrusted ZIP execution.
  Export to temporary file, publish only when complete, do not overwrite.
- Separate VidSetup version selection and source import remain future work;
  use trusted manifests, checksums and rollback, build source in isolated CI.

## Workflow
1. Read relevant files and docs before editing; avoid unrelated refactors.
2. Implement, test, benchmark, document changes; keep errors observable.
3. Run portable core tests and randomized interval/SIMD/ring tests; run
   Windows CI real-media roundtrip tests; test D3D11VA, H.264 encoder and
   WASAPI on real hardware before claiming native success.
4. Preserve GitHub checkout support for SHA1 and SHA256 repositories.
5. Version CMake, headers, manifest, workflow and changelog consistently.
