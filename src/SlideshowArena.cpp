#include "SlideshowArena.h"
#include "Platform.h"
#include "ChildProcess.h"
#include "Shaders.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace ssa;
using json = nlohmann::json;

#ifdef SSA_LANG_PT
#	define TR( en, pt ) pt
#	define SSA_ID "SSAP"
#	define SSA_NAME "Slideshow Arena PT"
#else
#	define TR( en, pt ) en
#	define SSA_ID "SSAE"
#	define SSA_NAME "Slideshow Arena"
#endif

static CFFGLPluginInfo PluginInfo( PluginFactory< SlideshowArena >, SSA_ID, SSA_NAME, 2, 1, 1, 0, FF_SOURCE,
                                   TR( "Slideshow of images and videos with transitions and music",
                                       "Slideshow de imagens e videos com transicoes e musica" ),
                                   "Slideshow Arena by Tiago Ventura" );

static const int kRes[][ 2 ] = { { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 }, { 1080, 1920 }, { 1080, 1080 } };
static const int kResCount   = 6;// option 0 = composition, 1..6 = kRes, 7 = custom

static unsigned Seed()
{
	const char* e = std::getenv( "SSA_SEED" );// tests
	return e ? (unsigned)std::atoi( e ) : std::random_device{}();
}

// ---------------------------------------------------------------------------

SlideshowArena::SlideshowArena() : timeline( Seed() )
{
	SetMinInputs( 0 );
	SetMaxInputs( 0 );
	for( auto& v : values )
		v = 0.0f;

	auto evt = [ & ]( Param p, const char* name, const char* group ) {
		SetParamInfo( p, name, FF_TYPE_EVENT, false );
		SetParamGroup( p, group );
	};
	auto boolean = [ & ]( Param p, const char* name, bool def, const char* group ) {
		SetParamInfo( p, name, FF_TYPE_BOOLEAN, def );
		SetParamGroup( p, group );
		values[ p ] = def ? 1.0f : 0.0f;
	};
	auto range = [ & ]( Param p, const char* name, float def, float lo, float hi, const char* group, bool integer = false ) {
		SetParamInfo( p, name, integer ? FF_TYPE_INTEGER : FF_TYPE_STANDARD, def );
		SetParamRange( p, lo, hi );
		if( auto* info = FindParamInfo( p ) )
			info->defaultFloatVal = def;// the SDK cuts defaults to 0..1
		SetParamGroup( p, group );
		values[ p ] = def;
	};
	auto option = [ & ]( Param p, const char* name, const std::vector< const char* >& items, int def, const char* group ) {
		SetOptionParamInfo( p, name, (unsigned int)items.size(), (float)def );
		for( size_t i = 0; i < items.size(); ++i )
			SetParamElementInfo( p, (unsigned int)i, items[ i ], (float)i );
		SetParamGroup( p, group );
		values[ p ] = (float)def;
	};
	const char* gCtl  = TR( "Control", "Controlo" );
	const char* gFile = TR( "Files", "Ficheiros" );
	const char* gOpt  = TR( "Options", "Opcoes" );
	const char* gPic  = TR( "Picture", "Imagem" );
	const char* gAud  = TR( "Audio", "Audio" );

	evt( P_PLAY, TR( "Play / Pause", "Play / Pausa" ), gCtl );
	evt( P_NEXT, TR( "Next", "Seguinte" ), gCtl );
	evt( P_PREV, TR( "Previous", "Anterior" ), gCtl );
	evt( P_RESTART, TR( "Restart", "Recomecar" ), gCtl );
	boolean( P_AUTOSTART, TR( "Auto Start", "Iniciar ao disparar" ), true, gCtl );
	option( P_ON_TRIGGER, TR( "On Trigger", "Ao disparar" ), { TR( "Restart", "Recomecar" ), TR( "Continue", "Continuar" ) }, 0, gCtl );
	evt( P_OPEN_PANEL, TR( "Open Panel", "Abrir painel" ), gCtl );

	range( P_NUMBER, TR( "Slideshow Number", "Slideshow numero" ), 1, 1, 99, gFile, true );
	SetFileParamInfo( P_PICK, TR( "Folder (pick a file)", "Pasta (escolhe 1 fich.)" ),
	                  { "jpg", "jpeg", "png", "bmp", "webp", "tif", "tiff", "tga", "heic", "mp4", "mov", "mkv", "avi", "wmv", "webm", "m4v", "mpg", "mpeg",
	                    "mxf", "ts", "gif", "json" },
	                  "" );
	SetParamGroup( P_PICK, gFile );
	option( P_SOURCE, TR( "Use", "Usar" ), { TR( "Folder if picked", "Pasta, se escolhida" ), TR( "Slideshow number", "Slideshow numero" ) }, 0, gFile );

	range( P_IMG_DUR, TR( "Image Duration", "Duracao da imagem" ), 5, 0.5f, 60, gOpt );
	option( P_DUR_UNIT, TR( "Duration In", "Duracao em" ), { TR( "Seconds", "Segundos" ), TR( "Minutes", "Minutos" ) }, 0, gOpt );
	range( P_TRANS_TIME, TR( "Transition Time (s)", "Tempo transicao (s)" ), 1, 0, 30, gOpt );
	option( P_TRANS_TYPE, TR( "Transition Type", "Tipo de transicao" ),
	        { TR( "Fade", "Fundido" ), TR( "Dissolve", "Dissolver" ), TR( "Wipe left", "Cortina <-" ), TR( "Wipe right", "Cortina ->" ),
	          TR( "Slide left", "Deslizar <-" ), TR( "Slide right", "Deslizar ->" ), TR( "Circle open", "Circulo" ), TR( "Cut", "Corte seco" ) },
	        TR_FADE, gOpt );
	boolean( P_SHUFFLE, TR( "Shuffle", "Aleatorio" ), false, gOpt );
	boolean( P_LOOP, TR( "Loop The List", "Repetir a lista" ), true, gOpt );
	range( P_FIT_TOTAL, TR( "Total Time Fit (min)", "Ajustar ao total (min)" ), 0, 0, 240, gOpt );
	boolean( P_FIT_AUDIO, TR( "Audio Time Fit", "Ajustar ao audio" ), false, gOpt );

	option( P_RES, TR( "Resolution", "Resolucao" ),
	        { TR( "Composition", "Composicao" ), "1280x720", "1920x1080", "2560x1440", "3840x2160", "1080x1920", "1080x1080", TR( "Custom", "Personalizada" ) },
	        0, gPic );
	range( P_WIDTH, TR( "Custom Width", "Largura" ), 1920, 64, 7680, gPic, true );
	range( P_HEIGHT, TR( "Custom Height", "Altura" ), 1080, 64, 7680, gPic, true );
	option( P_BACKGROUND, TR( "Background", "Fundo" ), { TR( "Black", "Preto" ), TR( "Transparent", "Transparente" ) }, 0, gPic );

	boolean( P_LOOP_AUDIO, TR( "Loop Audio", "Repetir o audio" ), true, gAud );
	range( P_VOLUME, TR( "Volume", "Volume" ), 1, 0, 1, gAud );
	boolean( P_MUTE, TR( "Mute", "Sem som" ), false, gAud );
	boolean( P_HINTS, TR( "On-Screen Help", "Ajuda no ecra" ), true, gPic );

}

// Resolume keeps one instance only to ask for the parameters: threads and files wait for a real clip
void SlideshowArena::StartUp()
{
	if( loader.joinable() )
		return;
	static std::atomic< int > count{ 0 };
	instanceNo = ++count;
	LengthsAcquire();
	SelectedShow();
	loader  = std::thread( [ this ]() { LoaderRun(); } );
	panelId = PanelRegister( this );
	Log( "Slideshow Arena %s (%s) clip %d", SSA_VERSION, SSA_NAME, instanceNo );
}

SlideshowArena::~SlideshowArena()
{
	if( !loader.joinable() )
		return;
	PanelUnregister( panelId );// waits for a request that is using this instance
	{
		std::lock_guard< std::mutex > l( loadMutex );
		loaderStop = true;
	}
	loadCv.notify_all();
	loader.join();
	LengthsRelease();
}

// ---------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------

FFResult SlideshowArena::SetFloatParameter( unsigned int index, float value )
{
	if( index >= P_COUNT )
		return FF_FAIL;
	const float old = values[ index ].exchange( value );
	if( value <= 0.5f )
		return FF_SUCCESS;
	// a press is a change to 1; a host that never sends the 0 back still gets its next press through
	const double now   = NowSteady();
	const bool pressed = old <= 0.5f || now - lastOn[ index ] > 0.7;
	lastOn[ index ]    = now;
	if( !pressed )
		return FF_SUCCESS;
	switch( index )
	{
		case P_PLAY: ++evPlay; break;
		case P_NEXT: ++evNext; break;
		case P_PREV: ++evPrev; break;
		case P_RESTART: ++evRestart; break;
		case P_OPEN_PANEL:
		{
			StartUp();// a clip that was never shown can be prepared too
			const std::string url = PanelUrl( panelId );
			Log( "Open Panel pressed (clip %d)", instanceNo );
			if( url.empty() )
				break;
			WritePanelShortcut( url );
			OpenUrl( url );
			break;
		}
		default: break;
	}
	return FF_SUCCESS;
}

float SlideshowArena::GetFloatParameter( unsigned int index )
{
	return index < P_COUNT ? values[ index ].load() : 0.0f;
}

FFResult SlideshowArena::SetTextParameter( unsigned int index, const char* value )
{
	if( index >= P_COUNT )
		return FF_FAIL;
	std::lock_guard< std::mutex > lock( paramMutex );
	texts[ index ] = value ? value : "";
	return FF_SUCCESS;
}

char* SlideshowArena::GetTextParameter( unsigned int index )
{
	if( index >= P_COUNT )
		return nullptr;
	std::lock_guard< std::mutex > lock( paramMutex );
	displayBuf = texts[ index ];
	return const_cast< char* >( displayBuf.c_str() );
}

char* SlideshowArena::GetParameterDisplay( unsigned int index )
{
	if( index == P_PICK )
		return GetTextParameter( index );
	return CFFGLPlugin::GetParameterDisplay( index );
}

int SlideshowArena::Opt( unsigned int i ) const
{
	return (int)std::lround( values[ i ].load() );
}

PlanOptions SlideshowArena::Options() const
{
	PlanOptions o;
	o.shuffle    = On( P_SHUFFLE );
	o.loop       = On( P_LOOP );
	o.imgDur     = std::max( 0.5, Val( P_IMG_DUR ) * ( Opt( P_DUR_UNIT ) == 1 ? 60.0 : 1.0 ) );
	o.transTime  = Val( P_TRANS_TIME );
	o.transType  = std::min( (int)TR_COUNT - 1, std::max( 0, Opt( P_TRANS_TYPE ) ) );
	o.fitTotal   = Val( P_FIT_TOTAL ) * 60.0;
	o.fitAudio   = On( P_FIT_AUDIO );
	return o;
}

void SlideshowArena::FrameSize( int outW, int outH, int& w, int& h ) const
{
	const int r = Opt( P_RES );
	w = outW, h = outH;
	if( r >= 1 && r <= kResCount )
		w = kRes[ r - 1 ][ 0 ], h = kRes[ r - 1 ][ 1 ];
	else if( r > kResCount )
		w = std::min( 7680, std::max( 64, Opt( P_WIDTH ) ) ), h = std::min( 7680, std::max( 64, Opt( P_HEIGHT ) ) );
}

// ---------------------------------------------------------------------------
// Panel (called from the web server's threads)
// ---------------------------------------------------------------------------

std::string SlideshowArena::PanelName()
{
	auto s = PanelShow();
	std::string n = s->IsFolder() ? PathToU8( U8Path( s->File() ).filename() ) : s->Get().name;
	if( n.empty() )
		n = "Slideshow " + std::to_string( Opt( P_NUMBER ) );
	return n + "  ·  clip " + std::to_string( instanceNo );
}

json SlideshowArena::PanelStatus()
{
	json j;
#ifdef SSA_LANG_PT
	j[ "lang" ] = "pt";
#else
	j[ "lang" ] = "en";
#endif
	j[ "version" ] = SSA_VERSION;
	j[ "number" ]  = Opt( P_NUMBER );
	{
		std::lock_guard< std::mutex > l( statusMutex );
		const bool live  = NowSteady() - lastRender < 1.0;
		j[ "status" ]    = { { "path", status.path },         { "index", status.index },   { "count", status.count },
			                 { "position", status.position }, { "total", status.total },   { "img", status.img },
			                 { "trans", status.trans },       { "audio", status.audio },   { "running", status.running },
			                 { "finished", status.finished }, { "waiting", status.waiting }, { "live", live },
			                 { "w", status.w },               { "h", status.h } };
	}
	const PlanOptions o = Options();
	j[ "options" ]      = { { "img_dur", o.imgDur },
		                    { "trans_time", o.transTime },
		                    { "trans_type", kTransitionKeys[ o.transType ] },
		                    { "shuffle", o.shuffle },
		                    { "loop", o.loop },
		                    { "fit_total", o.fitTotal },
		                    { "fit_audio", o.fitAudio },
		                    { "autostart", On( P_AUTOSTART ) },
		                    { "loop_audio", On( P_LOOP_AUDIO ) },
		                    { "volume", Val( P_VOLUME ) },
		                    { "mute", On( P_MUTE ) },
		                    { "res", Opt( P_RES ) },
		                    { "width", Opt( P_WIDTH ) },
		                    { "height", Opt( P_HEIGHT ) },
		                    { "background", Opt( P_BACKGROUND ) } };
	return j;
}

void SlideshowArena::PanelCommand( const std::string& cmd, const json& v )
{
	if( cmd == "play" )
		++evPlay;
	else if( cmd == "next" )
		++evNext;
	else if( cmd == "prev" )
		++evPrev;
	else if( cmd == "restart" )
		++evRestart;
	else if( cmd == "goto" && v.is_string() )
	{
		std::lock_guard< std::mutex > l( eventMutex );
		gotoPath = v.get< std::string >();
	}
	else if( cmd == "reread" )
	{
		LengthsForget();
		std::lock_guard< std::mutex > l( loadMutex );
		showKey = "\x01";// ffmpeg is looked for again
	}
}

void SlideshowArena::PanelOption( const std::string& key, const json& v )
{
	double x;
	if( key == "trans_type" && v.is_string() )
	{
		x = -1;
		for( int i = 0; i < TR_COUNT; ++i )
			if( v == kTransitionKeys[ i ] )
				x = i;
		if( x < 0 )
			return;
	}
	else if( v.is_boolean() )
		x = v.get< bool >() ? 1 : 0;
	else if( v.is_number() )
		x = v.get< double >();
	else
		return;
	if( !std::isfinite( x ) )
		return;

	std::lock_guard< std::mutex > l( eventMutex );
	auto set = [ & ]( unsigned p, double lo, double hi, double val ) {
		values[ p ] = (float)std::min( hi, std::max( lo, val ) );
		raise.push_back( p );
	};
	if( key == "img_dur" )
	{
		x = std::min( 3600.0, std::max( 0.5, x ) );
		set( P_DUR_UNIT, 0, 1, x > 60 ? 1 : 0 );
		set( P_IMG_DUR, 0.5, 60, x > 60 ? x / 60 : x );
	}
	else if( key == "trans_time" )
		set( P_TRANS_TIME, 0, 30, x );
	else if( key == "trans_type" )
		set( P_TRANS_TYPE, 0, TR_COUNT - 1, x );
	else if( key == "shuffle" )
		set( P_SHUFFLE, 0, 1, x );
	else if( key == "loop" )
		set( P_LOOP, 0, 1, x );
	else if( key == "fit_total" )
		set( P_FIT_TOTAL, 0, 240, x / 60 );
	else if( key == "fit_audio" )
		set( P_FIT_AUDIO, 0, 1, x );
	else if( key == "autostart" )
		set( P_AUTOSTART, 0, 1, x );
	else if( key == "loop_audio" )
		set( P_LOOP_AUDIO, 0, 1, x );
	else if( key == "volume" )
		set( P_VOLUME, 0, 1, x );
	else if( key == "mute" )
		set( P_MUTE, 0, 1, x );
	else if( key == "res" )
		set( P_RES, 0, kResCount + 1, x );
	else if( key == "width" )
		set( P_WIDTH, 64, 7680, x );
	else if( key == "height" )
		set( P_HEIGHT, 64, 7680, x );
	else if( key == "background" )
		set( P_BACKGROUND, 0, 1, x );
	else if( key == "number" )
	{
		set( P_NUMBER, 1, 99, x );
		set( P_SOURCE, 0, 1, 1 );
	}
}

std::shared_ptr< Show > SlideshowArena::PanelShow()
{
	return SelectedShow();
}

unsigned SlideshowArena::PanelRevision()
{
	return SelectedShow()->Revision();
}

Converter::Job SlideshowArena::PanelJob()
{
	Converter::Job j;
	j.show      = SelectedShow()->Get();
	j.opt       = Options();
	j.loopAudio = On( P_LOOP_AUDIO );
	if( j.show.name.empty() )
		j.show.name = "slideshow-" + std::to_string( Opt( P_NUMBER ) );
	std::lock_guard< std::mutex > l( statusMutex );
	int w = status.w > 0 ? status.w : 1920, h = status.h > 0 ? status.h : 1080;
	FrameSize( w, h, j.w, j.h );
	return j;
}

// ---------------------------------------------------------------------------
// The show in use
// ---------------------------------------------------------------------------

std::shared_ptr< Show > SlideshowArena::SelectedShow()
{
	std::string pick;
	{
		std::lock_guard< std::mutex > l( paramMutex );
		pick = texts[ P_PICK ];
	}
	const bool usePick    = !pick.empty() && Opt( P_SOURCE ) == 0;
	const std::string key = usePick ? pick : "#" + std::to_string( Opt( P_NUMBER ) );
	std::lock_guard< std::mutex > l( showMutex );
	if( key != showKey || !show )
	{
		show    = usePick ? OpenPickedShow( pick ) : OpenNumberedShow( Opt( P_NUMBER ) );
		showKey = key;
		showChanged = true;
		loadCv.notify_all();
	}
	return show;
}

void SlideshowArena::SyncShow( double now )
{
	auto s                  = SelectedShow();
	const bool other        = s.get() != syncedShow;
	const unsigned rev      = s->Revision();
	const unsigned lengths  = LengthsVersion();
	const unsigned ffRev    = ffmpegRev;
	PlanOptions o           = Options();
	const bool optChanged   = o.shuffle != lastOpt.shuffle || o.loop != lastOpt.loop || o.imgDur != lastOpt.imgDur || o.transTime != lastOpt.transTime ||
	                        o.transType != lastOpt.transType || o.fitTotal != lastOpt.fitTotal || o.fitAudio != lastOpt.fitAudio;
	if( !other && rev == syncedRev && lengths == syncedLengths && ffRev == syncedFfmpeg && !optChanged && !dirty && waitStart < 0 )
		return;
	std::string ff;
	{
		std::lock_guard< std::mutex > l( loadMutex );
		ff = ffmpeg;
	}
	if( other || rev != syncedRev || ffRev != syncedFfmpeg )
	{
		data = s->Get();
		fxOf.clear();
		for( auto& m : data.media )
			fxOf[ m.path ] = m.fx;
		bad.clear();
		audio.SetDevice( data.audioDevice );
		audio.SetFiles( data.audio, ff );
	}
	if( other )
		waitStart = now;
	syncedShow = s.get(), syncedRev = rev, syncedLengths = lengths, syncedFfmpeg = ffRev;
	dirty   = false;
	lastOpt = o;

	std::vector< Timeline::Item > items;
	pendingLengths = 0;
	for( auto& m : data.media )
	{
		if( IsImage( m.path ) )
		{
			if( !bad.count( m.path ) )
				items.push_back( { m.path, -1 } );
			continue;
		}
		double d = bad.count( m.path ) ? 0 : LengthOf( m.path, false, ff );
		if( d < 0 )
			++pendingLengths, d = 10;
		if( d > 0 )
			items.push_back( { m.path, d } );
	}
	listed     = (int)data.media.size();
	audioTotal = 0;
	bool known = true;
	for( auto& a : data.audio )
	{
		const double d = LengthOf( a, true, ff );
		known          = known && d >= 0;
		audioTotal += std::max( 0.0, d );
	}
	o.audioTotal = known ? audioTotal : 0;
	// the lengths of the videos decide the timing: a moment is given to read them before the first slide
	if( waitStart >= 0 && ( pendingLengths || ( o.fitAudio && !known ) ) && now - waitStart < 3 )
		return;
	if( waitStart >= 0 )
	{
		waitStart = -1;
		timeline.Configure( {}, o );// another slideshow starts from its beginning
	}
	timeline.Configure( items, o );
	firstPath = !items.empty() && items[ 0 ].dur < 0 && !o.shuffle ? items[ 0 ].path : std::string();
}

void SlideshowArena::Begin( bool triggered )
{
	const bool first = lastFrame < 0;
	if( !triggered )// Restart button
	{
		timeline.Restart( true );
		timeline.Run( true );
		audio.Restart();
		return;
	}
	if( !first && Opt( P_ON_TRIGGER ) == 1 )
		return;
	timeline.Restart();
	timeline.Run( On( P_AUTOSTART ) );
	if( !first )
		audio.Restart();
}

// ---------------------------------------------------------------------------
// Files -> textures
// ---------------------------------------------------------------------------

void SlideshowArena::LoaderRun()
{
	MediaThread com;
	Show* ffShow        = nullptr;
	unsigned ffShowRev  = 0;
	double nextScan     = 0;
	for( ;; )
	{
		AssetPtr job;
		std::vector< AssetPtr > dead;
		{
			std::unique_lock< std::mutex > l( loadMutex );
			loadCv.wait_for( l, std::chrono::milliseconds( 500 ), [ & ]() { return loaderStop || showChanged || !jobs.empty() || !trash.empty(); } );
			if( loaderStop )
				break;
			dead.swap( trash );
			if( !jobs.empty() )
				job = jobs.front(), jobs.pop_front();
		}
		dead.clear();// closing a video can take a moment: never on the render thread

		showChanged = false;
		auto s = SelectedShow();
		if( s.get() != ffShow || s->Revision() != ffShowRev || NowSteady() > nextScan )
		{
			if( s->IsFolder() )
				s->Rescan();
			ffShow = s.get(), ffShowRev = s->Revision();
			nextScan             = NowSteady() + 3;
			const std::string ff = FindFfmpeg( s->Get().ffmpeg );
			std::lock_guard< std::mutex > l( loadMutex );
			if( ff != ffmpeg )
			{
				ffmpeg = ff;
				if( !ff.empty() )
				{
					Log( "ffmpeg: %s", ff.c_str() );
					LengthsForget();// it may read what the system could not
				}
				++ffmpegRev;
			}
		}
		if( !job )
			continue;
		if( job->occ.video )
		{
			job->video.reset( new VideoPlayer( job->occ.path, job->ffmpeg ) );
			job->state = 1;
			continue;
		}
		const Asset& a = *job;
		auto scale     = [ & ]( int w, int h ) {
			const double sx = (double)a.frameW / w, sy = (double)a.frameH / h, k = std::max( 1.0, a.fx.size / 100.0 );
			switch( a.fx.aspect )
			{
				case ASP_FIT: return std::min( sx, sy ) * k;
				case ASP_CENTER: return 1.0;
				default: return std::max( sx, sy ) * k;
			}
		};
		const bool ok = LoadImageFile( job->occ.path, job->ffmpeg, scale, job->im );
		if( !ok )
			Log( "cannot read %s", job->occ.path.c_str() );
		job->state = ok ? 1 : 2;
	}
	std::lock_guard< std::mutex > l( loadMutex );
	jobs.clear();
	trash.clear();
}

void SlideshowArena::ReleaseTextures( Asset& a )
{
	for( GLuint& t : a.tex )
	{
		if( t )
			glDeleteTextures( 1, &t );
		t = 0;
	}
	a.texW = a.texH = 0;
	a.rows          = 0;
	a.ready         = false;
}

void SlideshowArena::UpdateAssets( int fw, int fh )
{
	std::set< int > keep;
	std::vector< AssetPtr > fresh, dead;
	auto reusable = [ & ]( const AssetPtr& a, const std::string& path ) {
		return a && a->ready && !a->occ.video && a->occ.path == path && a->fx.size >= fxOf[ path ].size &&
		       ( ( a->frameW >= fw && a->frameH >= fh ) || a->texW >= (int)a->origW );// enough pixels
	};
	for( const Timeline::Occ* o : { &timeline.Outgoing(), &timeline.Current(), &timeline.Upcoming() } )
	{
		if( !o->uid )
			continue;
		keep.insert( o->uid );
		if( assets.count( o->uid ) )
			continue;
		AssetPtr a = reusable( first, o->path ) ? first : nullptr;
		for( auto& kv : assets )
			if( !a && reusable( kv.second, o->path ) )
				a = kv.second;
		if( !a )
		{
			a      = std::make_shared< Asset >();
			a->occ = *o;
			a->fx  = fxOf[ o->path ];
			a->frameW = fw, a->frameH = fh;
			fresh.push_back( a );
		}
		assets[ o->uid ] = a;
	}
	for( auto it = assets.begin(); it != assets.end(); )
	{
		if( !firstPath.empty() && it->second != first && reusable( it->second, firstPath ) )
		{
			if( first )
				dead.push_back( first );
			first = it->second;
		}
		if( keep.count( it->first ) )
		{
			++it;
			continue;
		}
		dead.push_back( it->second );
		it = assets.erase( it );
	}
	if( first && first->occ.path != firstPath )
	{
		dead.push_back( first );
		first.reset();
	}
	dead.erase( std::remove_if( dead.begin(), dead.end(), [ & ]( const AssetPtr& a ) {
		return a == first || std::any_of( assets.begin(), assets.end(), [ & ]( auto& kv ) { return kv.second == a; } );
	} ), dead.end() );
	if( fresh.empty() && dead.empty() )
		return;
	{
		std::lock_guard< std::mutex > l( loadMutex );
		for( auto& a : fresh )
		{
			a->ffmpeg = ffmpeg;
			jobs.push_back( a );
		}
	}
	Drop( dead );
}

// textures go now, on the GL thread; decoders are closed by the loader
void SlideshowArena::Drop( std::vector< AssetPtr >& dead )
{
	{
		std::lock_guard< std::mutex > l( loadMutex );
		for( auto& a : dead )
		{
			ReleaseTextures( *a );
			jobs.erase( std::remove( jobs.begin(), jobs.end(), a ), jobs.end() );
			trash.push_back( a );
		}
	}
	dead.clear();
	loadCv.notify_all();
}

static GLuint NewTexture( int w, int h, GLenum internal, GLenum format, bool mips )
{
	GLuint t = 0;
	glGenTextures( 1, &t );
	glBindTexture( GL_TEXTURE_2D, t );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	glTexImage2D( GL_TEXTURE_2D, 0, (GLint)internal, w, h, 0, format, GL_UNSIGNED_BYTE, nullptr );
	return t;
}

void SlideshowArena::UploadFrame( Asset& a )
{
	const Frame& f = a.frame;
	if( a.texW != f.w || a.texH != f.h || a.nv12 != f.nv12 || !a.tex[ 0 ] )
	{
		ReleaseTextures( a );
		a.texW = f.w, a.texH = f.h, a.nv12 = f.nv12;
		a.tex[ 0 ] = f.nv12 ? NewTexture( f.w, f.h, GL_R8, GL_RED, false ) : NewTexture( f.w, f.h, GL_RGBA8, GL_RGBA, false );
		if( f.nv12 )
			a.tex[ 1 ] = NewTexture( f.w / 2, f.h / 2, GL_RG8, GL_RG, false );
	}
	glBindTexture( GL_TEXTURE_2D, a.tex[ 0 ] );
	glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, f.w, f.h, f.nv12 ? GL_RED : GL_RGBA, GL_UNSIGNED_BYTE, f.data.data() );
	if( f.nv12 )
	{
		glBindTexture( GL_TEXTURE_2D, a.tex[ 1 ] );
		glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, f.w / 2, f.h / 2, GL_RG, GL_UNSIGNED_BYTE, &f.data[ (size_t)f.w * f.h ] );
	}
	a.origW = f.w * a.video->Sar();
	a.origH = f.h;
	if( a.video->Rotate() % 180 )
		std::swap( a.origW, a.origH );
	a.ready = true;
}

// t = seconds since this file came in
void SlideshowArena::Upload( Asset& a, double t )
{
	if( a.state != 1 )
		return;
	if( a.occ.video )
	{
		if( a.video->Take( t, a.frame ) )
			UploadFrame( a );
		return;
	}
	if( a.ready )
		return;
	if( !a.tex[ 0 ] )
	{
		GLint maxTex = 0;
		glGetIntegerv( GL_MAX_TEXTURE_SIZE, &maxTex );
		const double k = (double)maxTex / std::max( a.im.w, a.im.h );
		if( k < 1 )
			Reduce( a.im, (int)( a.im.w * k ), (int)( a.im.h * k ) );
		a.texW = a.im.w, a.texH = a.im.h;
		a.origW = a.im.origW, a.origH = a.im.origH;
		a.tex[ 0 ] = NewTexture( a.im.w, a.im.h, GL_RGBA8, GL_RGBA, true );
	}
	// at most 6 MB per frame
	const int n = std::min( a.im.h - a.rows, std::max( 16, ( 6 << 20 ) / ( a.im.w * 4 ) ) );
	glBindTexture( GL_TEXTURE_2D, a.tex[ 0 ] );
	glTexSubImage2D( GL_TEXTURE_2D, 0, 0, a.rows, a.im.w, n, GL_RGBA, GL_UNSIGNED_BYTE, &a.im.px[ (size_t)a.rows * a.im.w * 4 ] );
	a.rows += n;
	if( a.rows >= a.im.h )
	{
		glGenerateMipmap( GL_TEXTURE_2D );
		a.ready = true;
		std::vector< uint8_t >().swap( a.im.px );
	}
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

FFResult SlideshowArena::InitGL( const FFGLViewportStruct* vp )
{
	progSlide = BuildProgram( "slide", kFullVS, kSlideFS );
	progMix   = BuildProgram( "mix", kFullVS, kMixFS );
	progText  = BuildProgram( "text", kTextVS, kTextFS );
	if( !progSlide || !progMix || !progText )
	{
		DeInitGL();
		return FF_FAIL;
	}
	glGenVertexArrays( 1, &vao );
	glGenVertexArrays( 1, &textVao );
	glGenBuffers( 1, &textVbo );
	glBindVertexArray( textVao );
	glBindBuffer( GL_ARRAY_BUFFER, textVbo );
	glEnableVertexAttribArray( 0 );
	glVertexAttribPointer( 0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof( float ), nullptr );
	glBindVertexArray( 0 );
	glBindBuffer( GL_ARRAY_BUFFER, 0 );
	StartUp();
	return CFFGLPlugin::InitGL( vp );
}

FFResult SlideshowArena::DeInitGL()
{
	std::vector< AssetPtr > dead;
	if( first )
		dead.push_back( first );
	for( auto& kv : assets )
		dead.push_back( kv.second );
	assets.clear();
	first.reset();
	Drop( dead );
	for( GLuint* p : { &progSlide, &progMix, &progText } )
	{
		if( *p )
			glDeleteProgram( *p );
		*p = 0;
	}
	for( GLuint* v : { &vao, &textVao } )
	{
		if( *v )
			glDeleteVertexArrays( 1, v );
		*v = 0;
	}
	if( textVbo )
		glDeleteBuffers( 1, &textVbo );
	textVbo = 0;
	rtA.Release();
	rtB.Release();
	font.ReleaseGL();
	return FF_SUCCESS;
}

static void Uni( GLuint p, const char* n, int v )
{
	glUniform1i( glGetUniformLocation( p, n ), v );
}
static void Uni( GLuint p, const char* n, float v )
{
	glUniform1f( glGetUniformLocation( p, n ), v );
}
static void Uni( GLuint p, const char* n, double x, double y )
{
	glUniform2f( glGetUniformLocation( p, n ), (float)x, (float)y );
}

void SlideshowArena::DrawSlide( RenderTarget& rt, const Asset& a, float bg )
{
	glBindFramebuffer( GL_FRAMEBUFFER, rt.fbo );
	glViewport( 0, 0, rt.w, rt.h );
	auto it      = fxOf.find( a.occ.path );
	const Fx fx  = it != fxOf.end() ? it->second : a.fx;// follows the panel while the slide is on screen
	const double W = rt.w, H = rt.h;
	double w = W, h = H;
	if( fx.aspect == ASP_FIT || fx.aspect == ASP_FILL )
	{
		const double sx = W / a.origW, sy = H / a.origH, s = fx.aspect == ASP_FIT ? std::min( sx, sy ) : std::max( sx, sy );
		w = a.origW * s, h = a.origH * s;
	}
	else if( fx.aspect == ASP_CENTER )
		w = a.origW, h = a.origH;
	w *= fx.size / 100, h *= fx.size / 100;
	const double r = fx.rot * 2 * 3.14159265358979 / 100;

	glUseProgram( progSlide );
	Uni( progSlide, "uTarget", W, H );
	Uni( progSlide, "uDraw", w, h );
	Uni( progSlide, "uRot", std::cos( r ), std::sin( r ) );
	Uni( progSlide, "uFlip", fx.flipH ? -1 : 1, fx.flipV ? -1 : 1 );
	Uni( progSlide, "uQuarter", a.video ? ( a.video->Rotate() / 90 ) & 3 : 0 );
	Uni( progSlide, "uMode", a.nv12 ? 1 : 0 );
	Uni( progSlide, "uBt709", a.video && !a.video->Bt709() ? 0 : 1 );
	Uni( progSlide, "uFullRange", a.video && a.video->FullRange() ? 1 : 0 );
	Uni( progSlide, "uBackground", bg );
	Uni( progSlide, "uTex0", 0 );
	Uni( progSlide, "uTex1", 1 );
	glActiveTexture( GL_TEXTURE1 );
	glBindTexture( GL_TEXTURE_2D, a.tex[ 1 ] );
	glActiveTexture( GL_TEXTURE0 );
	glBindTexture( GL_TEXTURE_2D, a.tex[ 0 ] );
	glBindVertexArray( vao );
	glDrawArrays( GL_TRIANGLES, 0, 3 );
}

void SlideshowArena::DrawHint( int W, int H, const std::vector< std::string >& lines )
{
	if( !fontLoaded )
	{
		font.Load( { "Segoe UI Semibold", "Helvetica Neue Medium", "Helvetica Neue", "Arial Bold", "Arial", "DejaVu Sans Bold" } );
		fontLoaded = true;
	}
	float em = std::min( W * 0.03f, H * 0.055f );
	std::vector< std::vector< float > > verts( 2 );
	std::vector< float > width( lines.size(), 0.0f );
	float widest = 0;
	for( size_t l = 0; l < lines.size(); ++l )
	{
		for( uint32_t c : DecodeUtf8( lines[ l ] ) )
			width[ l ] += font.Get( c ).advance * ( l ? 0.62f : 1.0f );
		widest = std::max( widest, width[ l ] );
	}
	if( widest * em > W * 0.86f )
		em = W * 0.86f / widest;
	const float boxW = widest * em + em * 2.0f, boxH = em * ( 1.2f + 1.05f * lines.size() );
	const float x0 = ( W - boxW ) / 2, y0 = ( H - boxH ) / 2;
	glEnable( GL_SCISSOR_TEST );
	glScissor( (int)x0, (int)y0, (int)boxW, (int)boxH );
	glClearColor( 0.05f, 0.06f, 0.08f, 0.88f );
	glClear( GL_COLOR_BUFFER_BIT );
	glScissor( (int)x0, (int)( y0 + boxH - em * 0.09f ), (int)boxW, std::max( 1, (int)( em * 0.09f ) ) );
	glClearColor( 0.30f, 0.55f, 1.0f, 1.0f );
	glClear( GL_COLOR_BUFFER_BIT );
	glDisable( GL_SCISSOR_TEST );
	float base = y0 + boxH - em * 1.5f;
	for( size_t l = 0; l < lines.size(); ++l )
	{
		const float s = em * ( l ? 0.62f : 1.0f );
		float pen     = ( W - width[ l ] * em ) / 2;
		auto& v       = verts[ l ? 1 : 0 ];
		for( uint32_t c : DecodeUtf8( lines[ l ] ) )
		{
			const Glyph& g = font.Get( c );
			if( !g.empty )
			{
				const float a[ 4 ] = { pen + g.pl * s, base + g.pb * s, pen + g.pr * s, base + g.pt * s };
				const float q[]    = { a[ 0 ], a[ 1 ], g.u0, g.v0, a[ 2 ], a[ 1 ], g.u1, g.v0, a[ 2 ], a[ 3 ], g.u1, g.v1,
					                   a[ 0 ], a[ 1 ], g.u0, g.v0, a[ 2 ], a[ 3 ], g.u1, g.v1, a[ 0 ], a[ 3 ], g.u0, g.v1 };
				v.insert( v.end(), q, q + 24 );
			}
			pen += g.advance * s;
		}
		base -= em * 1.0f;
	}
	glEnable( GL_BLEND );
	glBlendFunc( GL_ONE, GL_ONE_MINUS_SRC_ALPHA );
	glUseProgram( progText );
	Uni( progText, "uTarget", W, H );
	Uni( progText, "uAtlas", 0 );
	glActiveTexture( GL_TEXTURE0 );
	glBindTexture( GL_TEXTURE_2D, font.Texture() );
	glBindVertexArray( textVao );
	glBindBuffer( GL_ARRAY_BUFFER, textVbo );
	for( int i = 0; i < 2; ++i )
	{
		const float c = i ? 0.72f : 1.0f;
		glUniform4f( glGetUniformLocation( progText, "uColor" ), c, c, c, 1 );
		glBufferData( GL_ARRAY_BUFFER, (GLsizeiptr)( verts[ i ].size() * sizeof( float ) ), verts[ i ].data(), GL_STREAM_DRAW );
		glDrawArrays( GL_TRIANGLES, 0, (GLsizei)( verts[ i ].size() / 4 ) );
	}
	glBindBuffer( GL_ARRAY_BUFFER, 0 );
	glDisable( GL_BLEND );
}

FFResult SlideshowArena::ProcessOpenGL( ProcessOpenGLStruct* pGL )
{
	const GLuint hostFBO = pGL ? pGL->HostFBO : 0;
	const int W = (int)currentViewport.width, H = (int)currentViewport.height;
	if( W <= 0 || H <= 0 || !progMix )
		return FF_SUCCESS;

	const double now     = FrameClock();
	const double elapsed = lastFrame < 0 ? 0 : now - lastFrame;
	const bool triggered = lastFrame < 0 || elapsed > 1.0;// the clip was off and is shown again

	std::string go;
	{
		std::lock_guard< std::mutex > l( eventMutex );
		for( unsigned p : raise )
			RaiseParamEvent( p, FF_EVENT_FLAG_VALUE );
		raise.clear();
		go.swap( gotoPath );
	}
	SyncShow( now );
	if( triggered )
	{
		if( lastFrame >= 0 )
			Log( "clip %d is back after %.1f s", instanceNo, elapsed );
		Begin( true );
	}
	lastFrame = now;
	if( evRestart.exchange( 0 ) )
		Begin( false );
	if( evPlay.exchange( 0 ) & 1 )
	{
		if( timeline.Finished() )
			Begin( false );
		else
			timeline.Run( !timeline.Running() );
	}
	for( int n = evNext.exchange( 0 ); n > 0; --n )
		timeline.Next();
	for( int n = evPrev.exchange( 0 ); n > 0; --n )
		timeline.Previous();
	if( !go.empty() )
		timeline.GoTo( go );

	int fw, fh;
	FrameSize( W, H, fw, fh );
	UpdateAssets( fw, fh );
	auto ready = [ & ]( const Timeline::Occ& o ) {
		auto it = assets.find( o.uid );
		return it != assets.end() && it->second->ready;
	};
	timeline.Update( triggered ? 0 : elapsed, ready );
	UpdateAssets( fw, fh );// after a change of slide, the one that follows starts loading at once

	GLint oldAlign = 4;
	glGetIntegerv( GL_UNPACK_ALIGNMENT, &oldAlign );
	glPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
	glBindBuffer( GL_PIXEL_UNPACK_BUFFER, 0 );
	glActiveTexture( GL_TEXTURE0 );
	glDisable( GL_BLEND );
	const Timeline::Occ &cur = timeline.Current(), &out = timeline.Outgoing();
	for( auto& kv : assets )
	{
		Asset& a = *kv.second;
		Upload( a, kv.first == cur.uid ? timeline.Time() : kv.first == out.uid ? timeline.OutgoingTime() : 0 );
		if( a.state == 2 || ( a.state == 1 && a.video && a.video->Failed() ) )
			dirty = bad.insert( a.occ.path ).second || dirty;// left out from now on
	}

	const float bg    = Opt( P_BACKGROUND ) == 0 ? 1.0f : 0.0f;
	const bool curOk  = cur.uid && assets.count( cur.uid ) && assets[ cur.uid ]->ready;
	const bool outOk  = out.uid && assets.count( out.uid ) && assets[ out.uid ]->ready;
	const float blend = outOk ? (float)timeline.Blend() : 1.0f;
	if( curOk )
	{
		rtB.Ensure( fw, fh, GL_RGBA8 );
		DrawSlide( rtB, *assets[ cur.uid ], bg );
		if( blend < 1 )
		{
			rtA.Ensure( fw, fh, GL_RGBA8 );
			DrawSlide( rtA, *assets[ out.uid ], bg );
		}
	}
	glBindFramebuffer( GL_FRAMEBUFFER, hostFBO );
	glViewport( (GLint)currentViewport.x, (GLint)currentViewport.y, W, H );
	if( curOk )
	{
		glUseProgram( progMix );
		Uni( progMix, "uTarget", W, H );
		Uni( progMix, "uFrame", fw, fh );
		Uni( progMix, "uP", blend );
		Uni( progMix, "uType", Opt( P_TRANS_TYPE ) );
		Uni( progMix, "uBackground", bg );
		Uni( progMix, "uA", 1 );
		Uni( progMix, "uB", 0 );
		glActiveTexture( GL_TEXTURE1 );
		glBindTexture( GL_TEXTURE_2D, blend < 1 ? rtA.tex : 0 );
		glActiveTexture( GL_TEXTURE0 );
		glBindTexture( GL_TEXTURE_2D, rtB.tex );
		glBindVertexArray( vao );
		glDrawArrays( GL_TRIANGLES, 0, 3 );
	}
	else
	{
		glClearColor( 0, 0, 0, 0 );// until the first slide is ready the layers below stay visible
		glClear( GL_COLOR_BUFFER_BIT );
		if( On( P_HINTS ) && !timeline.Count() && waitStart < 0 && SelectedShow()->Listed() )
		{
			if( listed == 0 )
				DrawHint( W, H, { "Slideshow Arena", TR( "Click \"Open Panel\" to add images, videos and music", "Clica em «Abrir painel» para juntar imagens, vídeos e música" ) } );
			else
				DrawHint( W, H, { TR( "No readable files", "Nenhum ficheiro legível" ), TR( "Check the list in the panel", "Vê a lista no painel" ) } );
		}
	}
	for( GLenum u : { GL_TEXTURE1, GL_TEXTURE0 } )
	{
		glActiveTexture( u );
		glBindTexture( GL_TEXTURE_2D, 0 );
	}
	glBindVertexArray( 0 );
	glUseProgram( 0 );
	glPixelStorei( GL_UNPACK_ALIGNMENT, oldAlign );

	audio.SetLoop( On( P_LOOP_AUDIO ) );
	audio.SetVolume( On( P_MUTE ) ? 0.0f : Val( P_VOLUME ) );
	audio.Tick( timeline.Running() && curOk );

	{
		const Plan& p = timeline.GetPlan();
		std::lock_guard< std::mutex > l( statusMutex );
		status.path     = cur.path;
		status.index    = timeline.Index();
		status.count    = (int)timeline.Count();
		status.position = timeline.Position();
		status.total    = p.total;
		status.img      = p.img;
		status.trans    = p.trans;
		status.audio    = audioTotal;
		status.running  = timeline.Running() && !timeline.Finished();
		status.finished = timeline.Finished();
		status.waiting  = waitStart >= 0;
		status.w = W, status.h = H;
	}
	lastRender = NowSteady();
	return FF_SUCCESS;
}
