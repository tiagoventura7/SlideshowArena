#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ssa
{
/// Called once by every thread that decodes media (COM on Windows).
struct MediaThread
{
	MediaThread();
	~MediaThread();
};

// ---- pictures -------------------------------------------------------------

struct Image
{
	int w = 0, h = 0;        // pixels held
	int origW = 0, origH = 0;// size of the file's picture (EXIF orientation applied)
	std::vector< uint8_t > px;// RGBA, premultiplied, top row first
};
/// scale(origW, origH) = the largest scale the picture will be drawn at; anything bigger is reduced here, not on the GPU.
bool LoadImageFile( const std::string& path, const std::string& ffmpeg, const std::function< double( int, int ) >& scale, Image& out );
void Reduce( Image& im, int w, int h );// area average

// ---- video ----------------------------------------------------------------

struct Frame
{
	int w = 0, h = 0;
	bool nv12 = true;           // else RGBA premultiplied
	std::vector< uint8_t > data;// tightly packed
	double pts = 0;
};
class VideoReader
{
public:
	virtual ~VideoReader() = default;
	virtual bool Read( Frame& f ) = 0;// false = end
	int rotate    = 0;    // degrees clockwise to show it upright (phones)
	double sar    = 1;    // pixel aspect ratio
	bool bt709    = true;
	bool fullRange = false;
};
/// The system's decoders (Media Foundation / AVFoundation), GIFs, then ffmpeg when it is installed.
std::unique_ptr< VideoReader > OpenVideo( const std::string& path, const std::string& ffmpeg );
double ProbeDuration( const std::string& path, bool audio, const std::string& ffmpeg );// seconds, 0 = cannot be read

/// Decodes ahead of time on its own thread.
class VideoPlayer
{
public:
	VideoPlayer( const std::string& path, const std::string& ffmpeg );
	~VideoPlayer();
	bool Ready() const { return ready; }
	bool Failed() const { return failed; }
	/// The newest frame due at t (seconds from the start). false = keep showing the previous one.
	bool Take( double t, Frame& out );
	int Rotate() const { return rotate; }
	double Sar() const { return sar; }
	bool Bt709() const { return bt709; }
	bool FullRange() const { return fullRange; }

private:
	void Run( std::string path, std::string ffmpeg );
	std::thread th;
	std::mutex m;
	std::condition_variable cv;
	std::deque< Frame > queue;
	std::vector< Frame > spare;
	bool stop = false;
	std::atomic< bool > ready{ false }, failed{ false };
	std::atomic< int > rotate{ 0 };
	std::atomic< double > sar{ 1 };
	std::atomic< bool > bt709{ true }, fullRange{ false };
};

// ---- audio files: 48 kHz stereo float ---------------------------------------

class AudioReader
{
public:
	virtual ~AudioReader()                                = default;
	virtual size_t Read( float* interleaved, size_t frames ) = 0;// 0 = end
	virtual double Duration() { return 0; }
};
std::unique_ptr< AudioReader > OpenAudio( const std::string& path, const std::string& ffmpeg );

// ---- one implementation per system ------------------------------------------

std::unique_ptr< VideoReader > NativeVideo( const std::string& path );
std::unique_ptr< AudioReader > NativeAudio( const std::string& path );
double NativeDuration( const std::string& path, bool audio );
bool NativeImage( const std::string& path, int& w, int& h, std::vector< uint8_t >& rgba );// straight alpha, upright

// ---- lengths of files, read once in the background ----------------------------

/// The background thread lives while there are plugin instances (Acquire / Release).
void LengthsAcquire();
void LengthsRelease();
/// seconds; -1 = being read, 0 = unreadable
double LengthOf( const std::string& path, bool audio, const std::string& ffmpeg );
unsigned LengthsVersion();// changes when a new length is known
void LengthsForget();     // reads them again (files replaced, ffmpeg installed)

}// namespace ssa
