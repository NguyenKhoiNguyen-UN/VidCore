# C ABI usage and ownership
Call vc_get_api(VC_ABI_VERSION), check abi_version and struct_size before using
new trailing fields; version does not imply capability. Set struct_size on all
input/output structs with that field. Return code zero means success.
last_error() is thread-local; retrieve immediately after a failure.

Example (link against the provided import library / DLL):
```cpp
#include <vidcore/vidcore.hpp>
int main(){
    auto c=vidcore::create();
    auto& a=vidcore::api();
    vc_id src=0,clip=0;
    vc_media_info i{}; i.struct_size=sizeof(i);
    vidcore::check(a.import_file(c.get(),"my-video.mp4",&src,&i));
    auto d=vidcore::clip(src,0,i.duration,(i.video?VC_VIDEO:0)|(i.audio?VC_AUDIO:0));
    vidcore::check(a.add_clip(c.get(),&d,&clip));
    auto f=vidcore::render(c.get(),0,1280,720);
    auto pixels=vidcore::info(f); // borrowed BGRA bytes while f remains alive
}
```

- Frame info render_backend reports CPU/D3D11 composition, decode_flags reports actual decoded frame sources (CPU, D3D11VA, synthetic). Identity paths can bypass composition. Frame handles remain valid after context destruction and are released with
  release_frame. Never free SDK allocations with host C++ allocator.
- Import, synchronous render, mix, thumbnail, waveform, export and audio_start
  can block. Call from host workers, not the UI thread. All paths UTF-8.
- request_preview captures the current project revision; poll_preview returns
  pending, success with owned frame handle, cancelled if superseded, or error.
  Each result may be taken only once. Poll modestly or integrate host wake-up
  scheduling; no tight busy loop. On edits request a new preview revision.
- Mutations copy and publish an immutable snapshot; add_clips inserts atomically
  and rebuilds the interval index once. Source IDs cannot be removed yet (destroy
  context to unload project). Source media edits are non-destructive.
- export_mp4 runs on the caller worker; progress callback may return nonzero to
  cancel. Do not destroy context inside callback. Only one export per context.
  Final destination must not exist; use another name or explicitly manage it in
  host. H.264 encoder selected at open; if hardware driver fails mid-export,
  retry to a new/nonexistent target with prefer_hardware=0.
- audio_start takes immutable timeline snapshot, starts buffered playback with
  its own decode session. After timeline mutations restart audio as needed.
  audio_position estimates the consumed sample clock from WASAPI padding.
- Context destroy joins preview/audio workers. Do not destroy while caller
  threads have active API calls. Releasing a frame is independent of context.
- Time is microseconds. Timeline supports variable input frame timestamps,
  rational output frame rate 1–120 fps. Track numbers determine layer order.
  Transform x/y expressed as fractions of canvas width/height, scale relative
  to fit-in output, rotation degrees, opacity 0–1, brightness -1–1,
  saturation 0–4 and linear audio gain 0–8.
- Keyframe offsets relative to clip start. Before first/after last keyframe,
  nearest keyframe value holds; linear, hold or smoothstep segment interpolation.
