#pragma once
#include "Show.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace ssa
{
/// "Convert to MP4": renders a slideshow with ffmpeg, in the background.
class Converter
{
public:
	~Converter();
	struct Job
	{
		ShowData show;
		PlanOptions opt;
		int w = 1920, h = 1080;
		bool loopAudio = true;
	};
	struct Status
	{
		int state   = 0;// 0 idle, 1 running, 2 done, 3 failed
		double done = 0;// 0..1
		double eta  = -1;
		std::string file, error;
	};
	bool Start( const Job& job );
	void Cancel() { cancel = true; }
	Status Get();

private:
	void Run( Job job );
	std::thread th;
	std::mutex m;
	Status st;
	std::atomic< bool > cancel{ false };
};

}// namespace ssa
