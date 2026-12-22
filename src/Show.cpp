#include "Show.h"
#include "Platform.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

using json   = nlohmann::json;
namespace fs = std::filesystem;

namespace ssa
{
const char* const kAspectKeys[ ASP_COUNT ]    = { "fit", "fill", "stretch", "center" };
const char* const kTransitionKeys[ TR_COUNT ] = { "fade",      "dissolve",   "wipeleft",   "wiperight",
	                                              "slideleft", "slideright", "circleopen", "none" };

void Fx::Clamp()
{
	auto fix = []( float v, float lo, float hi, float d ) { return std::isfinite( v ) ? std::min( hi, std::max( lo, v ) ) : d; };
	rot      = fix( rot, -100, 100, 0 );
	size     = fix( size, 5, 400, 100 );
	aspect   = std::min( (int)ASP_COUNT - 1, std::max( 0, aspect ) );
}

static std::string Ext( const std::string& p )
{
	size_t dot = p.find_last_of( '.' ), sep = p.find_last_of( "/\\" );
	if( dot == std::string::npos || ( sep != std::string::npos && dot < sep ) )
		return {};
	std::string e = p.substr( dot + 1 );
	for( char& c : e )
		c = (char)std::tolower( (unsigned char)c );
	return e;
}
bool IsImage( const std::string& p )
{
	static const std::set< std::string > s = { "jpg", "jpeg", "png", "bmp", "webp", "tif", "tiff", "tga", "heic" };
	return s.count( Ext( p ) ) > 0;
}
bool IsVideo( const std::string& p )
{
	static const std::set< std::string > s = { "mp4", "mov", "mkv", "avi", "wmv", "webm", "m4v", "mpg", "mpeg", "mxf", "ts", "gif" };
	return s.count( Ext( p ) ) > 0;
}
bool IsAudio( const std::string& p )
{
	static const std::set< std::string > s = { "mp3", "wav", "flac", "aac", "m4a", "ogg", "opus", "oga", "wma", "aif", "aiff" };
	return s.count( Ext( p ) ) > 0;
}

std::vector< std::string > ListFolder( const std::string& dir )
{
	std::vector< std::string > out;
	std::error_code ec;
	for( fs::directory_iterator it( U8Path( dir ), fs::directory_options::skip_permission_denied, ec ), end; !ec && it != end;
	     it.increment( ec ) )
	{
		std::error_code e2;
		if( !it->is_regular_file( e2 ) )
			continue;
		std::string p = PathToU8( it->path() ), n = PathToU8( it->path().filename() );
		if( n.rfind( "._", 0 ) != 0 && ( IsImage( p ) || IsVideo( p ) ) )
			out.push_back( p );
	}
	auto low = []( const std::string& s ) {
		std::string r = s;
		for( char& c : r )
			c = (char)std::tolower( (unsigned char)c );
		return r;
	};
	std::sort( out.begin(), out.end(), [ & ]( const std::string& a, const std::string& b ) { return low( a ) < low( b ); } );
	return out;
}

// ---------------------------------------------------------------------------
// JSON (same keys as the "slideshow" object of a Multi-Monitor Player show)
// ---------------------------------------------------------------------------

std::string ShowToJson( const ShowData& d )
{
	json j;
	j[ "app" ]   = "SlideshowArena";
	j[ "name" ]  = d.name;
	j[ "media" ] = json::array();
	json fx      = json::object();
	for( const Slide& s : d.media )
	{
		j[ "media" ].push_back( s.path );
		if( s.fx.IsDefault() )
			continue;
		json f = json::object();
		if( s.fx.rot != 0 )
			f[ "rot" ] = s.fx.rot;
		if( s.fx.size != 100 )
			f[ "size" ] = s.fx.size;
		if( s.fx.aspect != ASP_FIT )
			f[ "asp" ] = kAspectKeys[ s.fx.aspect ];
		if( s.fx.flipH )
			f[ "fh" ] = true;
		if( s.fx.flipV )
			f[ "fv" ] = true;
		fx[ s.path ] = f;
	}
	j[ "fx" ]           = fx;
	j[ "audio" ]        = d.audio;
	j[ "audio_device" ] = d.audioDevice;
	j[ "ffmpeg" ]       = d.ffmpeg;
	j[ "conv_vbr" ]     = d.convVbr;
	j[ "conv_fps" ]     = d.convFps;
	j[ "conv_abr" ]     = d.convAbr;
	j[ "conv_asr" ]     = d.convAsr;
	j[ "conv_preset" ]  = d.convPreset;
	return j.dump( 1, ' ', false, json::error_handler_t::replace );
}

static const json* FindShow( const json& j, int depth )
{
	if( depth > 8 )
		return nullptr;
	if( j.is_object() )
	{
		auto it = j.find( "media" );
		if( it != j.end() && it->is_array() && std::all_of( it->begin(), it->end(), []( const json& v ) { return v.is_string(); } ) )
			return &j;
		for( auto& kv : j.items() )
			if( const json* r = FindShow( kv.value(), depth + 1 ) )
				return r;
	}
	else if( j.is_array() )
		for( auto& v : j )
			if( const json* r = FindShow( v, depth + 1 ) )
				return r;
	return nullptr;
}

bool ShowFromJson( const std::string& text, ShowData& out )
{
	json root = json::parse( text, nullptr, false );
	if( root.is_discarded() )
		return false;
	const json* s = FindShow( root, 0 );
	if( !s )
		return false;
	const json& j = *s;
	ShowData d;
	auto str = [ & ]( const char* k, std::string& v ) {
		if( j.contains( k ) && j[ k ].is_string() )
			v = j[ k ].get< std::string >();
	};
	auto num = [ & ]( const char* k, double lo, double hi, auto& v ) {
		if( j.contains( k ) && j[ k ].is_number() )
		{
			double x = j[ k ].get< double >();
			if( x >= lo && x <= hi )
				v = (std::decay_t< decltype( v ) >)x;
		}
	};
	str( "name", d.name );
	str( "audio_device", d.audioDevice );
	str( "ffmpeg", d.ffmpeg );
	str( "conv_preset", d.convPreset );
	num( "conv_vbr", 0, 200000, d.convVbr );
	num( "conv_fps", 1, 120, d.convFps );
	num( "conv_abr", 32, 640, d.convAbr );
	num( "conv_asr", 8000, 192000, d.convAsr );
	static const std::set< std::string > presets = { "ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow" };
	if( !presets.count( d.convPreset ) )
		d.convPreset = "veryfast";

	std::set< std::string > seen;
	for( auto& v : j[ "media" ] )
	{
		Slide sl;
		sl.path = v.get< std::string >();
		if( sl.path.empty() || !seen.insert( sl.path ).second || d.media.size() >= 5000 )
			continue;
		if( j.contains( "fx" ) && j[ "fx" ].is_object() )
		{
			auto it = j[ "fx" ].find( sl.path );
			if( it != j[ "fx" ].end() && it->is_object() )
			{
				const json& f = *it;
				if( f.contains( "rot" ) && f[ "rot" ].is_number() )
					sl.fx.rot = f[ "rot" ].get< float >();
				if( f.contains( "size" ) && f[ "size" ].is_number() )
					sl.fx.size = f[ "size" ].get< float >();
				if( f.contains( "asp" ) && f[ "asp" ].is_string() )
					for( int a = 0; a < ASP_COUNT; ++a )
						if( f[ "asp" ] == kAspectKeys[ a ] )
							sl.fx.aspect = a;
				sl.fx.flipH = f.contains( "fh" ) && f[ "fh" ].is_boolean() && f[ "fh" ].get< bool >();
				sl.fx.flipV = f.contains( "fv" ) && f[ "fv" ].is_boolean() && f[ "fv" ].get< bool >();
				sl.fx.Clamp();
			}
		}
		d.media.push_back( sl );
	}
	if( j.contains( "audio" ) && j[ "audio" ].is_array() )
		for( auto& v : j[ "audio" ] )
			if( v.is_string() && d.audio.size() < 2000 )
				d.audio.push_back( v.get< std::string >() );
	out = d;
	return true;
}

// ---------------------------------------------------------------------------
// Shows, shared by every plugin instance that uses the same file
// ---------------------------------------------------------------------------

static std::mutex gShowsM;
static std::map< std::string, std::weak_ptr< Show > > gShows;

ShowData Show::Get() const
{
	std::lock_guard< std::mutex > l( m );
	return data;
}

void Show::Edit( const std::function< void( ShowData& ) >& fn )
{
	std::lock_guard< std::mutex > l( m );
	if( folder )
		return;
	fn( data );
	++rev;
	if( !WriteFileAtomic( file, ShowToJson( data ) ) )
		Log( "could not save %s", file.c_str() );
}

void Show::Load()
{
	std::vector< unsigned char > b;
	if( ReadFile( file, b ) && !ShowFromJson( std::string( b.begin(), b.end() ), data ) )
	{
		// keep the unreadable file: the next change would overwrite it
		std::error_code ec;
		fs::copy_file( U8Path( file ), U8Path( file + ".bak" ), fs::copy_options::overwrite_existing, ec );
		Log( "%s is not a slideshow file (copy kept as .bak)", file.c_str() );
	}
}

void Show::Rescan()
{
	if( !folder )
		return;
	auto files = ListFolder( file );
	std::lock_guard< std::mutex > l( m );
	bool same = files.size() == data.media.size();
	for( size_t i = 0; same && i < files.size(); ++i )
		same = files[ i ] == data.media[ i ].path;
	listed = true;
	if( same )
		return;
	data.media.clear();
	for( auto& f : files )
		data.media.push_back( { f, Fx() } );
	++rev;
}

static std::shared_ptr< Show > Shared( const std::string& key, const std::function< std::shared_ptr< Show >() >& make )
{
	std::lock_guard< std::mutex > l( gShowsM );
	if( auto s = gShows[ key ].lock() )
		return s;
	auto s        = make();
	gShows[ key ] = s;
	return s;
}

std::shared_ptr< Show > OpenNumberedShow( int n )
{
	char name[ 40 ];
	std::snprintf( name, sizeof( name ), "slideshow-%02d.json", std::min( 99, std::max( 1, n ) ) );
	std::string file = PathToU8( U8Path( DataDir() ) / name );
	return Shared( file, [ & ]() {
		auto s  = std::make_shared< Show >();
		s->file = file;
		s->Load();
		return s;
	} );
}

std::shared_ptr< Show > OpenPickedShow( const std::string& path )
{
	const bool isJson = Ext( path ) == "json";
	std::string key   = isJson ? path : PathToU8( U8Path( path ).parent_path() );
	return Shared( key, [ & ]() {
		auto s    = std::make_shared< Show >();
		s->file   = key;
		s->folder = !isJson;
		if( isJson )
			s->Load();
		return s;// folders are listed by the plugin's worker (they may be on a slow network drive)
	} );
}

// ---------------------------------------------------------------------------

Plan MakePlan( const std::vector< double >& durs, const PlanOptions& o )
{
	Plan p;
	double t     = o.transType == TR_NONE ? 0.0 : std::max( 0.0, o.transTime );
	const int n  = (int)durs.size();
	double vids  = 0;
	int nImg     = 0;
	for( double d : durs )
	{
		d < 0 ? (void)++nImg : (void)( vids += d );
		if( d >= 0 )
			t = std::min( t, std::max( 0.0, d / 2 - 0.05 ) );// a transition cannot be longer than half a clip
	}
	double img    = o.imgDur;
	double target = o.fitAudio && o.audioTotal > 0 ? o.audioTotal : o.fitTotal > 0 ? o.fitTotal : 0.0;
	if( target > 0 && nImg )
		img = ( target - vids + std::max( 0, n - 1 ) * t ) / nImg;
	img = std::max( { img, t + 0.2, 0.5 } );
	double shortest = 1e18;
	for( double d : durs )
	{
		p.clips.push_back( d < 0 ? img : d );
		shortest = std::min( shortest, p.clips.back() );
		p.total += p.clips.back();
	}
	if( n && t > 0 )
		t = std::min( t, std::max( 0.0, shortest / 2 - 0.05 ) );
	p.total -= std::max( 0, n - 1 ) * t;
	p.trans = t;
	p.img   = img;
	return p;
}

}// namespace ssa
