# 0.1.0 source release candidate — validation and limitations
Implemented in source: independent DLL C ABI, snapshots / interval index /
keyframes, CPU composition + native D3D11 HLSL compositor, bounded free frame
pool, async latest-wins preview, synthetic source, FFmpeg local import / seek /
resample / H.264+Aac export, thumbnails, waveform, SIMD mixing, WASAPI ring
playback, CLI and Windows-only release workflow.

Verified in Linux authoring environment using g++ C++20, no FFmpeg headers:
- core_tests: API negotiation, synthetic source, exact clip times, render,
  transform/opacity keyframe, mixing, waveform, cancellation, 10k clip bulk
  insertion and interval query, invalid input.
- internal_tests: randomized interval comparisons against brute force, SIMD
  parity, rational time and sample-index roundtrip, SPSC ring wrapping/underrun.
- Synthetic benchmark only; not a laptop or real codec measurement.
- No Windows SDK or FFmpeg development headers available in authoring runtime.
  Windows native code, FFmpeg source compilation, deployment ZIP, H.264/AAC
  roundtrip and actual HD620/WASAPI behavior are NOT verified yet.

The Windows workflow includes mandatory real-media integration test (generate
H.264/AAC, reopen, seek/decode, mix, cancel export, check CPU/automatic render).
It may report CPU fallback on a virtual runner. Native hardware proof requires
running representative H.264/HEVC clips, measuring actual decoder paths,
GPU utilization, dropped frames, frame times, audio underruns and peak RAM
on user laptop. No guarantee of 30/60 FPS.

Remaining work:
- Actual GPU interop (same adapter/shared device + imported texture + lifetime
  synchronization) with VidUI, zero-copy decoder/render/encoder pipeline,
  proper render-graph scheduling/fusion, GPU memory budget monitoring.
- Full image color management (HDR/P010, YUV conversion/display color space),
  image alpha, blur/transitions/masks/LUT, proxies, persistent thumbnail/disk
  cache, full audio DSP/VST, playback state/error/events and seeking.
- More advanced source seek/index support, cancellation of blocked I/O,
  device-loss recovery, multi-stream and multi-audio-pair timeline support,
  untrusted media worker isolation/fuzzing, actual performance profiling.
- Source framework ZIP selection/install/version management belongs to future
  VidSetup, and project serialization/undo/UI belongs to application integration.
