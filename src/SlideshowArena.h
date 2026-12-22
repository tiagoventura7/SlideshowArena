#pragma once
#include <FFGLSDK.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "Audio.h"
#include "FontAtlas.h"
#include "GLUtil.h"
#include "Media.h"
#include "Server.h"
#include "Show.h"
#include "Timeline.h"

enum Param : unsigned int
{
	// Control
	P_PLAY = 0,
	P_NEXT,
	P_PREV,
	P_RESTART,
	P_AUTOSTART,
	P_ON_TRIGGER,
	P_OPEN_PANEL,
	// Files
	P_NUMBER,
	P_PICK,
	P_SOURCE,
	// Options
	P_IMG_DUR,
	P_DUR_UNIT,
	P_TRANS_TIME,
	P_TRANS_TYPE,
	P_SHUFFLE,
	P_LOOP,
	P_FIT_TOTAL,
	P_FIT_AUDIO,
	// Picture
	P_RES,
	P_WIDTH,
	P_HEIGHT,
	P_BACKGROUND,
	// Audio
	P_LOOP_AUDIO,
	P_VOLUME,
	P_MUTE,
	P_HINTS,
	P_COUNT
};

class SlideshowArena : public CFFGLPlugin, public ssa::PanelTarget
{
public:
	SlideshowArena();
	~SlideshowArena() override;

	FFResult InitGL( const FFGLViewportStruct* vp ) override;
	FFResult ProcessOpenGL( ProcessOpenGLStruct* pGL ) override;
	FFResult DeInitGL() override;

	FFResult SetFloatParameter( unsigned int index, float value ) override;
	float GetFloatParameter( unsigned int index ) override;
	FFResult SetTextParameter( unsigned int index, const char* value ) override;
	char* GetTextParameter( unsigned int index ) override;
	char* GetParameterDisplay( unsigned int index ) override;

	// panel (server threads)
	std::string PanelName() override;
	nlohmann::json PanelStatus() override;
	void PanelCommand( const std::string& cmd, const nlohmann::json& value ) override;
	void PanelOption( const std::string& key, const nlohmann::json& value ) override;
	std::shared_ptr< ssa::Show > PanelShow() override;
	ssa::Converter::Job PanelJob() override;
	unsigned PanelRevision() override;

private:
	// A file on its way to the screen: decoded by the loader thread (pictures) or its own thread (videos),
	// uploaded a few rows per frame so that big photos never make the output stutter.
	struct Asset
	{
		ssa::Timeline::Occ occ;
		ssa::Fx fx;
		int frameW = 0, frameH = 0;
		std::string ffmpeg;
		std::atomic< int > state{ 0 };// 0 loading, 1 decoded, 2 failed
		ssa::Image im;
		std::unique_ptr< ssa::VideoPlayer > video;
		// GL thread
		GLuint tex[ 2 ] = { 0, 0 };
		int texW = 0, texH = 0;
		bool nv12     = false;
		int rows      = 0;
		bool ready    = false;
		double origW = 0, origH = 0;
		ssa::Frame frame;
	};
	typedef std::shared_ptr< Asset > AssetPtr;

	float Val( unsigned i ) const { return values[ i ]; }
	int Opt( unsigned i ) const;
	bool On( unsigned i ) const { return values[ i ] > 0.5f; }
	ssa::PlanOptions Options() const;
	void FrameSize( int outW, int outH, int& w, int& h ) const;
	std::shared_ptr< ssa::Show > SelectedShow();
	void SyncShow( double now );
	void UpdateAssets( int fw, int fh );
	void Upload( Asset& a, double t );
	void UploadFrame( Asset& a );
	void DrawSlide( ssa::RenderTarget& rt, const Asset& a, float bg );
	void DrawHint( int W, int H, const std::vector< std::string >& lines );
	void ReleaseTextures( Asset& a );
	void Drop( std::vector< AssetPtr >& dead );
	void StartUp();
	void LoaderRun();
	void Begin( bool triggered );

	std::atomic< float > values[ P_COUNT ];
	double lastOn[ P_COUNT ] = {};// when each button was last sent as pressed
	std::string texts[ P_COUNT ];
	mutable std::mutex paramMutex;
	std::string displayBuf;
	std::atomic< int > evPlay{ 0 }, evNext{ 0 }, evPrev{ 0 }, evRestart{ 0 };
	std::mutex eventMutex;
	std::vector< unsigned > raise;// parameters changed from the panel, to be announced to Resolume
	std::string gotoPath;

	// show in use
	mutable std::mutex showMutex;
	std::shared_ptr< ssa::Show > show;
	std::string showKey = "\x01";
	std::string ffmpeg;// found by the loader
	std::atomic< unsigned > ffmpegRev{ 1 };
	ssa::Show* syncedShow   = nullptr;
	unsigned syncedRev      = 0;
	unsigned syncedLengths  = 0;
	unsigned syncedFfmpeg   = 0;
	bool dirty              = true;
	ssa::ShowData data;
	std::unordered_map< std::string, ssa::Fx > fxOf;
	std::set< std::string > bad;// pictures that could not be decoded
	int pendingLengths = 0, listed = 0;
	double waitStart = -1;
	double audioTotal = 0;
	ssa::PlanOptions lastOpt;
	ssa::Timeline timeline;
	ssa::AudioPlayer audio;

	// loader
	std::thread loader;
	std::mutex loadMutex;
	std::condition_variable loadCv;
	std::deque< AssetPtr > jobs;
	std::vector< AssetPtr > trash;
	bool loaderStop = false;
	std::atomic< bool > showChanged{ true };

	std::map< int, AssetPtr > assets;// by Occ uid (two appearances of a picture share one)
	AssetPtr first;                  // the first picture stays loaded: the clip starts at once when it is triggered again
	std::string firstPath;

	// status for the panel
	mutable std::mutex statusMutex;
	struct
	{
		std::string path;
		int index = -1, count = 0;
		double position = 0, total = 0, img = 0, trans = 0, audio = 0;
		bool running = false, finished = false, live = false, waiting = false;
		int w = 0, h = 0;
	} status;
	std::atomic< double > lastRender{ -100 };

	double lastFrame = -1;
	int panelId      = 0;
	int instanceNo   = 0;

	GLuint progSlide = 0, progMix = 0, progText = 0, vao = 0, textVao = 0, textVbo = 0;
	ssa::RenderTarget rtA, rtB;
	ssa::FontAtlas font;
	bool fontLoaded = false;
};
