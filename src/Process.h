#pragma once
#include <string>
#include <vector>

namespace ssa
{
/// A child process without a console window, with one of its outputs readable.
class Process
{
public:
	enum Capture
	{
		CaptureOut,
		CaptureErr
	};
	Process() = default;
	~Process();
	Process( const Process& )            = delete;
	Process& operator=( const Process& ) = delete;
	bool Start( const std::vector< std::string >& args, Capture what );
	int Read( void* buf, int size );// blocks; <= 0 = end
	bool ReadAll( void* buf, size_t size );
	void Kill();
	int Wait();// exit code

private:
	void Close();
#ifdef _WIN32
	void* proc = nullptr;
	void* pipe = nullptr;
#else
	int pid  = -1;
	int pipe = -1;
#endif
	int code = -1;
};

/// The ffmpeg program: the given path, next to the plugin's data folder, or the usual places. "" when there is none.
std::string FindFfmpeg( const std::string& configured );

}// namespace ssa
