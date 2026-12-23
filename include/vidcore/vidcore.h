#ifndef VIDCORE_H
#define VIDCORE_H
#include <stdint.h>
#include <stddef.h>
#if defined(_WIN32)
# if defined(VC_BUILD_DLL)
#  define VC_API __declspec(dllexport)
# elif defined(VC_USE_DLL)
#  define VC_API __declspec(dllimport)
# else
#  define VC_API
# endif
#else
# define VC_API __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define VC_VERSION "0.1.0"
#define VC_ABI_VERSION 1u
#define VC_AUDIO_RATE 48000u
#define VC_AUDIO_CHANNELS 2u
typedef struct vc_context vc_context;
typedef struct vc_frame vc_frame;
typedef uint64_t vc_id;
typedef int64_t vc_time; /* microseconds; nonnegative timeline positions */
enum { VC_OK=0,VC_INVALID=1,VC_NOT_FOUND=2,VC_UNSUPPORTED=3,VC_IO=4,VC_FAILED=5,VC_PENDING=6,VC_CANCELLED=7,VC_BUSY=8 };
enum { VC_VIDEO=1,VC_AUDIO=2 };
enum { VC_CPU_ONLY=1,VC_NO_HW_DECODE=2 };
enum { VC_RENDER_CPU=1,VC_RENDER_D3D11=2 };
enum { VC_DECODE_SOFTWARE=1,VC_DECODE_D3D11VA=2,VC_DECODE_SYNTHETIC=4 };
enum { VC_PARAM_X=1,VC_PARAM_Y=2,VC_PARAM_SCALE=3,VC_PARAM_ROTATION=4,VC_PARAM_OPACITY=5,VC_PARAM_BRIGHTNESS=6,VC_PARAM_SATURATION=7,VC_PARAM_GAIN=8 };
typedef struct vc_config {
    uint32_t struct_size,flags;
    uint64_t cache_bytes; /* 0 = adaptive; excludes external frames held by callers */
    uint32_t max_open_readers; /* 0 = adaptive */
} vc_config;
typedef struct vc_hardware {
    uint32_t struct_size,logical_threads,physical_memory_mb,avx2,sse42,d3d11,ffmpeg,d3d11va_candidate,wasapi;
    char adapter[128];
    char codec_version[64];
} vc_hardware;
typedef struct vc_media_info {
    uint32_t struct_size,width,height,video,audio,sample_rate,channels,fps_num,fps_den;
    vc_time duration;
    char video_codec[48],audio_codec[48];
} vc_media_info;
typedef struct vc_clip_desc {
    uint32_t struct_size,flags,track; /* larger track draws above smaller track */
    vc_id source;
    vc_time start,duration,source_in;
    float x,y,scale,rotation,opacity,brightness,saturation,gain; /* x/y fraction of output dimensions; rotation degrees, gain linear */
} vc_clip_desc;
typedef struct vc_keyframe {
    vc_time offset; /* relative to clip start */
    uint32_t parameter,interpolation; /* 0 linear, 1 hold, 2 smoothstep */
    float value;
} vc_keyframe;
typedef struct vc_frame_info {
    uint32_t struct_size,width,height,stride,render_backend;
    vc_time timestamp;
    const uint8_t* bgra; /* borrowed until release_frame */
    uint64_t revision;
    uint32_t decode_flags; /* actual frame source(s), bitmask */
} vc_frame_info;
typedef struct vc_stats {
    uint32_t struct_size,live_sources,live_clips,open_reader_limit;
    uint64_t revision,cache_budget_bytes,frame_pool_bytes,preview_requests,preview_completed,preview_discarded;
} vc_stats;
typedef struct vc_export_config {
    uint32_t struct_size,width,height,fps_num,fps_den,video_bitrate,audio_bitrate,prefer_hardware;
    vc_time start,duration; /* duration 0 = remaining timeline */
} vc_export_config;
typedef int (*vc_progress_fn)(void* user,uint64_t done,uint64_t total); /* nonzero cancels; runs on caller thread */
/* All functions are exception-safe, allocations stay within their owning DLL.
   No context destruction while another call is active. Mutations/sync rendering
   use snapshots; async preview results are owned by caller on successful poll.
   Error text is thread-local, valid until the next API call on that thread.
   Paths are UTF-8, local files only. No API requires VidUI. */
typedef struct vc_api {
    uint32_t abi_version,struct_size;
    const char* version;
    const char* (*last_error)(void);
    int (*hardware)(vc_hardware*);
    vc_context* (*create)(const vc_config*);
    void (*destroy)(vc_context*);
    int (*import_file)(vc_context*,const char*,vc_id*,vc_media_info*);
    int (*add_test_source)(vc_context*,uint32_t,uint32_t,vc_time,vc_id*);
    int (*source_info)(vc_context*,vc_id,vc_media_info*);
    int (*add_clip)(vc_context*,const vc_clip_desc*,vc_id*);
    int (*update_clip)(vc_context*,vc_id,const vc_clip_desc*);
    int (*remove_clip)(vc_context*,vc_id);
    int (*set_keyframe)(vc_context*,vc_id,const vc_keyframe*);
    int (*clear_keyframes)(vc_context*,vc_id,uint32_t);
    vc_time (*duration)(vc_context*);
    int (*render)(vc_context*,vc_time,uint32_t,uint32_t,vc_frame**);
    int (*frame_info)(const vc_frame*,vc_frame_info*);
    void (*release_frame)(vc_frame*);
    int (*request_preview)(vc_context*,vc_time,uint32_t,uint32_t,uint64_t*);
    int (*poll_preview)(vc_context*,uint64_t,vc_frame**);
    int (*mix_audio)(vc_context*,vc_time,uint32_t,float*); /* caller owns frames*2 float output */
    int (*audio_start)(vc_context*,vc_time);
    int (*audio_stop)(vc_context*);
    vc_time (*audio_position)(vc_context*);
    int (*export_mp4)(vc_context*,const char*,const vc_export_config*,vc_progress_fn,void*);
    int (*thumbnail)(vc_context*,vc_id,vc_time,uint32_t,uint32_t,vc_frame**);
    int (*waveform)(vc_context*,vc_id,vc_time,vc_time,uint32_t,float*); /* caller owns bin count floats */
    int (*stats)(vc_context*,vc_stats*);
    int (*add_clips)(vc_context*,const vc_clip_desc*,size_t,vc_id*); /* atomic bulk insert */
} vc_api;
VC_API const vc_api* vc_get_api(uint32_t requested_abi);
#ifdef __cplusplus
}
#endif
#endif
