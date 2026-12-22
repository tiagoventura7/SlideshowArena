#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ssa
{
/// The slideshow's music: the files one after the other on a sound device of the computer
/// (Resolume does not take audio from FFGL plugins).
class AudioPlayer
{
public:
	AudioPlayer();
	~AudioPlayer();
	void SetFiles( const std::vector< std::string >& files, const std::string& ffmpeg );
	void SetDevice( const std::string& name );// "" = system default
	void SetLoop( bool on ) { loop = on; }
	void SetVolume( float v ) { volume = v; }
	void Restart() { ++restarts; }
	/// Every frame: the music only sounds while the clip is being rendered.
	void Tick( bool play );

	static std::vector< std::string > Devices();

private:
	struct Impl;
	void Run();
	void Fill( float* out, unsigned frames );
	friend struct Impl;

	std::unique_ptr< Impl > d;
	std::mutex m;
	std::vector< std::string > files;
	std::string ffmpeg, device;
	std::atomic< unsigned > filesRev{ 0 }, deviceRev{ 0 }, restarts{ 0 };
	std::atomic< bool > loop{ true }, wantPlay{ false }, stop{ false };
	std::atomic< float > volume{ 1 };
	std::atomic< double > lastTick{ -10 };
	std::thread th;
};

}// namespace ssa
