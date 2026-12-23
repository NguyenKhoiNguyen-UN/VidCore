#include "internal.hpp"
namespace vc {
bool media_available(){return false;}
std::string media_version(){return "not compiled";}
vc_media_info probe_file(const std::string&){throw Error(VC_UNSUPPORTED,"FFmpeg backend not built");}
std::unique_ptr<Reader> open_reader(const Source&,bool){throw Error(VC_UNSUPPORTED,"FFmpeg backend not built");}
void export_media(Session&,const Snapshot&,const std::string&,const vc_export_config&,vc_progress_fn,void*){throw Error(VC_UNSUPPORTED,"FFmpeg backend not built");}
}
