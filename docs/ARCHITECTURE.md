# Architecture and performance
Host (VidEditX or CLI) -> C ABI -> Runtime -> immutable Snapshot (timeline)
   -> independent Session per preview/sync/export/AudioProducer
   -> source Readers (LRU, bounded count)
   -> FFmpeg Decoder (D3D11VA candidate, CPU fallback)
   -> BGRA scaled frame (AVFrame staging needed for hardware decode)
   -> FramePool -> layer compositing CPU or D3D11/HLSL -> BGRA output
   -> host, or FFmpeg H.264/AAC encoder -> MP4 temp -> completed output file.

Audio: FFmpeg audio stream -> 48k interleaved stereo float -> one-second source
chunk cache -> timeline mix (runtime AVX2 for constant gain; scalar for animated
gain) -> SPSC ring -> shared-mode WASAPI event consumer. Export uses its own
mix session, with AAC packet muxing. Preview and audio decode sessions do not
share mutable FFmpeg contexts.

- Runtime baseline x64; AVX2 intrinsics in src/avx.cpp alone, CPUID and XGETBV
  dispatch. Frame storage reused with bounded free-list; sessions retain one
  exact timestamp/revision render result. Single opaque identity layer at same
  dimensions bypasses composite and copies where possible; preview targets
  actual dimensions. Decoder keeps at most two lookahead/preceding frame refs
  plus codec-owned surfaces. Reader LRU defaults 2 or 4 by physical RAM.
- Segment tree stores maximum interval end; binary partition by start plus
  subtree pruning avoids worst scan caused by a long spanning clip. Bulk API
  builds once. Timeline currently uses copy-on-edit snapshots, not persistent
  tree updates.
- Latest preview slot supersedes older requests, cooperative cancellation on
  file decode and synthetic source. D3D11 draws/readback are not interruptible
  mid-command; stale result is dropped. No render graph optimizer yet.
- D3D11 compositor lazily creates a hardware device; shader compiled once per
  session, reuses source/target/staging and state. Shader in d3d11.cpp makes
  deployment independent of external shader assets. CPU fallback on failure.
  Dense layer sets use CPU streaming to bound transient BGRA data.
- CPU and GPU implement transform/rotation/opacity and brightness/saturation.
  BGRA SDR opaque input, nearest sampling, simple color matrix selection;
  no linear-light HDR, color management, alpha media, complex FX or masks.
- Cache budgets default 32 MiB retained free frame storage on <=8 GB-class
  machines, 96 MiB on >=8 GB; not a process RSS limit. In-flight, external
  frames and driver codec surfaces additional. GPU integrated memory is shared.
- Export attempts Media Foundation H.264 hardware then software then OpenH264
  if available while opening. AAC output uses 48k stereo. H.264 MF support
  depends on build, Windows edition and driver. Hardware failure during
  encode is reported; restart without hardware preference.
- API/SDK versioning is independent of VidUI. Future host bridge must negotiate
  device/adapter, texture import, synchronization and lifetime. Current path
  explicitly stages GPU data back to CPU; no zero-copy claim.
