// Linux (tests only): no system decoders, everything goes through ffmpeg.
#include "Media.h"
namespace ssa
{
MediaThread::MediaThread() {}
MediaThread::~MediaThread() {}
std::unique_ptr< VideoReader > NativeVideo( const std::string& ) { return nullptr; }
std::unique_ptr< AudioReader > NativeAudio( const std::string& ) { return nullptr; }
double NativeDuration( const std::string&, bool ) { return 0; }
bool NativeImage( const std::string&, int&, int&, std::vector< uint8_t >& ) { return false; }
}// namespace ssa
