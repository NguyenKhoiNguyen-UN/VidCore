#include "internal.hpp"
namespace vc {
void platform_hardware(vc_hardware& h){copy_str(h.adapter,"CPU only");}
std::unique_ptr<Gpu> make_gpu(){return {};}
std::unique_ptr<AudioPlayer> start_audio(std::shared_ptr<const Snapshot>,std::shared_ptr<FramePool>,uint32_t,uint32_t,bool,vc_time){throw Error(VC_UNSUPPORTED,"WASAPI is Windows only");}
}
