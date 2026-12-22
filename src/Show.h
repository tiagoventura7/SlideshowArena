#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace ssa
{
enum Aspect
{
	ASP_FIT,
	ASP_FILL,
	ASP_STRETCH,
	ASP_CENTER,
	ASP_COUNT
};
enum Transition
{
	TR_FADE,
	TR_DISSOLVE,
	TR_WIPE_LEFT,
	TR_WIPE_RIGHT,
	TR_SLIDE_LEFT,
	TR_SLIDE_RIGHT,
	TR_CIRCLE,
	TR_NONE,
	TR_COUNT
};
extern const char* const kAspectKeys[ ASP_COUNT ];    // "fit" ... as in Multi-Monitor Player shows
extern const char* const kTransitionKeys[ TR_COUNT ]; // "fade" ... (= ffmpeg xfade names)

/// Effects of one file.
struct Fx
{
	float rot   = 0;  // % of a full turn, clockwise (-100..100)
	float size  = 100;// % (5..400)
	int aspect  = ASP_FIT;
	bool flipH  = false;
	bool flipV  = false;
	void Clamp();
	bool IsDefault() const { return rot == 0 && size == 100 && aspect == ASP_FIT && !flipH && !flipV; }
};

struct Slide
{
	std::string path;
	Fx fx;
};

/// What a slideshow file (.json) holds: the lists, the per-file effects and the MP4 export settings.
struct ShowData
{
	std::string name;
	std::vector< Slide > media;
	std::vector< std::string > audio;
	std::string audioDevice;// "" = system default
	std::string ffmpeg;     // "" = automatic
	int convVbr            = 0;// kbit/s, 0 = automatic (CRF)
	double convFps         = 25;
	int convAbr            = 192;
	int convAsr            = 48000;
	std::string convPreset = "veryfast";
};

std::string ShowToJson( const ShowData& d );
/// Reads a slideshow file, or the first slideshow found inside a Multi-Monitor Player show / preset.
bool ShowFromJson( const std::string& text, ShowData& out );

bool IsImage( const std::string& path );
bool IsVideo( const std::string& path );// includes .gif
bool IsAudio( const std::string& path );
std::vector< std::string > ListFolder( const std::string& dir );// images and videos, sorted by name

class Show
{
public:
	ShowData Get() const;
	void Edit( const std::function< void( ShowData& ) >& fn );// saves and bumps the revision
	unsigned Revision() const { return rev; }
	const std::string& File() const { return file; }
	bool IsFolder() const { return folder; }
	bool Listed() const { return !folder || listed; }// false until a folder was read for the first time
	void Rescan();// folder shows: looks for new / removed files

private:
	friend std::shared_ptr< Show > OpenNumberedShow( int );
	friend std::shared_ptr< Show > OpenPickedShow( const std::string& );
	void Load();
	mutable std::mutex m;
	ShowData data;
	std::string file;
	bool folder = false;
	std::atomic< bool > listed{ false };
	std::atomic< unsigned > rev{ 1 };
};

/// Slideshow n of the user's Documents/SlideshowArena folder (created on the first change).
std::shared_ptr< Show > OpenNumberedShow( int n );
/// .json = that slideshow file; an image / video = every image and video of its folder.
std::shared_ptr< Show > OpenPickedShow( const std::string& path );

// ---------------------------------------------------------------------------

struct PlanOptions
{
	bool shuffle      = false;
	bool loop         = true;
	double imgDur     = 5;
	double transTime  = 1;
	int transType     = TR_FADE;
	double fitTotal   = 0;// seconds, 0 = off
	bool fitAudio     = false;
	double audioTotal = 0;
};
struct Plan
{
	double img   = 5;// seconds each image stays (transitions included)
	double trans = 1;
	double total = 0;
	std::vector< double > clips;
};
/// durations[i] = length of video i, or < 0 for an image.
Plan MakePlan( const std::vector< double >& durations, const PlanOptions& o );

}// namespace ssa
