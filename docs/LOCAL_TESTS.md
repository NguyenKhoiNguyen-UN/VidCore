# Local test record (2026-12-23)
Environment: Linux x64, g++ C++20; FFmpeg development headers and Windows SDK
unavailable. Built a shared-library core with stub media/platform, separately
compiled AVX2 translation unit (-mavx2), runtime dispatch, and no global AVX2.

Observed PASS:
- ABI, hardware report, timeline, bulk interval index, keyframes, BGRA render,
  AVX dispatch/mix, waveform, async cancellation and invalid input.
- Randomized interval queries, SIMD scalar parity, rational frame time,
  audio SPSC ring.
- C11 public header compile, CLI hardware command, YAML/JSON parsing.
- Synthetic 720p CPU benchmark ~199 frames/s in this environment, ~5 ms/frame.
  200 synthetic 10 ms audio blocks ~1.7 ms total. Free frame pool ~7.0 MiB.
  These values are synthetic developer-machine timings only; they are not
  measured on the laptop, not codec performance and not playback FPS guarantees.

Pending: actual Windows CMake/FFmpeg build, real media roundtrip, native GPU,
WASAPI playback and deployment test on a machine without developer tools.
