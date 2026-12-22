#include "Server.h"
#include "Audio.h"
#include "Media.h"
#include "Platform.h"
#include "ChildProcess.h"
#include "WebAssets.h"
#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <stb_image_write.h>
#include <thread>

#ifdef _WIN32
#	include <winsock2.h>
#	include <ws2tcpip.h>
#	include <shlobj.h>
typedef SOCKET sock_t;
static const sock_t kBadSock = INVALID_SOCKET;
#	define CloseSock closesocket
#else
#	include <arpa/inet.h>
#	include <fcntl.h>
#	include <netinet/in.h>
#	include <poll.h>
#	include <sys/socket.h>
#	include <unistd.h>
typedef int sock_t;
static const sock_t kBadSock = -1;
#	define CloseSock close
#endif
#ifndef MSG_NOSIGNAL
#	define MSG_NOSIGNAL 0
#endif

using json   = nlohmann::json;
namespace fs = std::filesystem;

namespace ssa
{
namespace
{
struct Request
{
	std::string method, path, query, body;
	std::map< std::string, std::string > headers;// lower-case names
	std::string Param( const std::string& name ) const;
};
struct Response
{
	int status       = 200;
	std::string type = "application/json; charset=utf-8";
	std::string body;
	std::string extra;// more header lines
};

struct Service
{
	std::mutex m;// targets
	std::map< int, PanelTarget* > targets;
	int ids = 0;

	std::mutex life;
	std::string key;
	int port      = 0;
	sock_t listen = kBadSock;
	std::atomic< bool > run{ false };
	std::vector< std::thread > threads;
	std::mutex qm;
	std::condition_variable qcv;
	std::deque< sock_t > queue;

	struct Thumb
	{
		std::string jpg;
		int w = 0, h = 0;
	};
	std::mutex tm;
	std::map< std::string, Thumb > thumbs;
	std::map< std::string, std::pair< int, int > > sizes;
};
Service& S()
{
	static Service* s = new Service;// never destroyed (see LengthsRelease)
	return *s;
}

std::string Lower( std::string s )
{
	for( auto& c : s )
		c = (char)std::tolower( (unsigned char)c );
	return s;
}
std::string UrlDecode( const std::string& s )
{
	std::string o;
	for( size_t i = 0; i < s.size(); ++i )
		if( s[ i ] == '%' && i + 2 < s.size() && std::isxdigit( (unsigned char)s[ i + 1 ] ) && std::isxdigit( (unsigned char)s[ i + 2 ] ) )
			o += (char)std::stoi( s.substr( i + 1, 2 ), nullptr, 16 ), i += 2;
		else
			o += s[ i ] == '+' ? ' ' : s[ i ];
	return o;
}
std::string Request::Param( const std::string& name ) const
{
	for( size_t p = 0; p < query.size(); )
	{
		size_t e       = std::min( query.size(), query.find( '&', p ) );
		std::string kv = query.substr( p, e - p );
		size_t eq      = kv.find( '=' );
		if( kv.substr( 0, eq ) == name )
			return eq == kv.npos ? "" : UrlDecode( kv.substr( eq + 1 ) );
		p = e + 1;
	}
	return {};
}
std::string Dump( const json& j )
{
	return j.dump( -1, ' ', false, json::error_handler_t::replace );
}
Response Error( int status, const std::string& e )
{
	Response r;
	r.status = status;
	r.body   = Dump( { { "error", e } } );
	return r;
}

// ---------------------------------------------------------------------------
// Thumbnails
// ---------------------------------------------------------------------------

bool VideoPicture( const std::string& path, const std::string& ff, int size, Image& im )
{
	auto r = OpenVideo( path, ff );
	if( !r )
		return false;
	// not the first frame (often black): the first one after a second that is not dark, or the brightest of the first five
	Frame f, best;
	double bestL = -1, t0 = -1;
	for( int n = 0; n < 400 && r->Read( f ); ++n )
	{
		if( t0 < 0 )
			t0 = f.pts;
		const double t = f.pts - t0;
		if( bestL >= 0 && t < 1 )
			continue;
		const size_t px = (size_t)f.w * f.h, step = std::max< size_t >( 1, px / 2000 );
		double l = 0;
		size_t c = 0;
		for( size_t i = 0; i < px; i += step, ++c )
			l += f.nv12 ? f.data[ i ] : f.data[ i * 4 + 1 ];
		l /= (double)c;
		if( l > bestL )
			bestL = l, best = f;
		if( ( t >= 1 && l >= 40 ) || t >= 5 )
			break;
	}
	if( bestL < 0 )
		return false;
	const int turns = ( r->rotate / 90 ) & 3;
	const double vw = best.w * r->sar, vh = best.h;
	const double k = std::min( 1.0, size / std::max( vw, vh ) );
	int w = std::max( 1, (int)std::lround( vw * k ) ), h = std::max( 1, (int)std::lround( vh * k ) );
	std::vector< uint8_t > a( (size_t)w * h * 4 );
	for( int y = 0; y < h; ++y )
		for( int x = 0; x < w; ++x )
		{
			const int sx = std::min( best.w - 1, (int)( ( x + 0.5 ) * best.w / w ) ), sy = std::min( best.h - 1, (int)( ( y + 0.5 ) * best.h / h ) );
			uint8_t* o = &a[ ( (size_t)y * w + x ) * 4 ];
			if( best.nv12 )
			{
				const uint8_t* uv = &best.data[ (size_t)best.w * ( best.h + sy / 2 ) + sx / 2 * 2 ];
				const double Y = ( best.data[ (size_t)sy * best.w + sx ] - 16 ) * 1.164, U = ( uv[ 0 ] - 128 ) * 1.138, V = ( uv[ 1 ] - 128 ) * 1.138;
				const double c[ 3 ] = { Y + ( r->bt709 ? 1.5748 : 1.402 ) * V, Y - ( r->bt709 ? 0.1873 : 0.3441 ) * U - ( r->bt709 ? 0.4681 : 0.7141 ) * V,
					                    Y + ( r->bt709 ? 1.8556 : 1.772 ) * U };
				for( int i = 0; i < 3; ++i )
					o[ i ] = (uint8_t)std::min( 255.0, std::max( 0.0, c[ i ] ) );
				o[ 3 ] = 255;
			}
			else
				std::memcpy( o, &best.data[ ( (size_t)sy * best.w + sx ) * 4 ], 4 );
		}
	im.w = w, im.h = h, im.origW = (int)std::lround( vw ), im.origH = best.h;
	im.px = a;
	if( turns )
	{
		const int W = turns & 1 ? h : w, H = turns & 1 ? w : h;
		for( int y = 0; y < H; ++y )
			for( int x = 0; x < W; ++x )
			{
				const int sx = turns == 1 ? y : turns == 2 ? w - 1 - x : w - 1 - y, sy = turns == 1 ? h - 1 - x : turns == 2 ? h - 1 - y : x;
				std::memcpy( &im.px[ ( (size_t)y * W + x ) * 4 ], &a[ ( (size_t)sy * w + sx ) * 4 ], 4 );
			}
		im.w = W, im.h = H;
		if( turns & 1 )
			std::swap( im.origW, im.origH );
	}
	return true;
}

Response ThumbResponse( const std::string& path, int size, const std::string& ff )
{
	size = std::min( 1280, std::max( 32, size ) );
	std::error_code ec;
	auto stamp            = fs::last_write_time( U8Path( path ), ec );
	const std::string key = path + "|" + std::to_string( size ) + "|" + std::to_string( (long long)stamp.time_since_epoch().count() );
	Response r;
	r.type  = "image/jpeg";
	r.extra = "Cache-Control: private, max-age=60\r\n";
	{
		std::lock_guard< std::mutex > l( S().tm );
		auto it = S().thumbs.find( key );
		if( it != S().thumbs.end() )
		{
			r.body = it->second.jpg;
			return r;
		}
	}
	Image im;
	const bool ok = IsImage( path ) ? LoadImageFile( path, ff, [ & ]( int w, int h ) { return (double)size / std::max( w, h ); }, im )
	                : IsVideo( path ) ? VideoPicture( path, ff, size, im )
	                                  : false;
	if( !ok )
		return Error( 404, "unreadable" );
	std::vector< uint8_t > rgb( (size_t)im.w * im.h * 3 );
	for( size_t i = 0, n = (size_t)im.w * im.h; i < n; ++i )
		std::memcpy( &rgb[ i * 3 ], &im.px[ i * 4 ], 3 );
	stbi_write_jpg_to_func( []( void* c, void* d, int n ) { ( (std::string*)c )->append( (const char*)d, (size_t)n ); }, &r.body, im.w, im.h, 3, rgb.data(), 86 );
	std::lock_guard< std::mutex > l( S().tm );
	if( S().thumbs.size() > 600 )
		S().thumbs.clear();
	S().thumbs[ key ] = { r.body, im.origW, im.origH };
	S().sizes[ path ] = { im.origW, im.origH };
	return r;
}

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------

json Places()
{
	json out = json::array();
	auto add = [ & ]( const char* id, const fs::path& p ) {
		std::error_code ec;
		if( fs::is_directory( p, ec ) )
			out.push_back( { { "id", id }, { "path", PathToU8( p ) } } );
	};
#ifdef _WIN32
	const std::pair< const char*, const KNOWNFOLDERID* > known[] = { { "desktop", &FOLDERID_Desktop },   { "pictures", &FOLDERID_Pictures },
		                                                             { "videos", &FOLDERID_Videos },     { "music", &FOLDERID_Music },
		                                                             { "documents", &FOLDERID_Documents }, { "downloads", &FOLDERID_Downloads } };
	for( auto& k : known )
	{
		PWSTR p = nullptr;
		if( SUCCEEDED( SHGetKnownFolderPath( *k.second, 0, nullptr, &p ) ) && p )
			add( k.first, fs::path( p ) );
		CoTaskMemFree( p );
	}
	const DWORD drives = GetLogicalDrives();
	for( int i = 0; i < 26; ++i )
		if( drives & ( 1u << i ) )
		{
			wchar_t root[] = { (wchar_t)( L'A' + i ), L':', L'\\', 0 };
			if( GetDriveTypeW( root ) != DRIVE_NO_ROOT_DIR )
				out.push_back( { { "id", "drive" }, { "path", PathToU8( fs::path( root ) ) } } );
		}
#else
	const char* h = std::getenv( "HOME" );
	const fs::path home( h ? h : "/" );
	add( "desktop", home / "Desktop" );
	add( "pictures", home / "Pictures" );
	add( "videos", home / "Movies" );
	add( "videos", home / "Videos" );
	add( "music", home / "Music" );
	add( "documents", home / "Documents" );
	add( "downloads", home / "Downloads" );
	add( "home", home );
	std::error_code ec;
	for( fs::directory_iterator it( "/Volumes", ec ), end; !ec && it != end; it.increment( ec ) )
		add( "drive", it->path() );
#endif
	return out;
}

json Browse( const std::string& path )
{
	json j;
	j[ "path" ] = path;
	fs::path p  = U8Path( path );
	j[ "parent" ] = p.has_relative_path() ? PathToU8( p.parent_path() ) : "";
	std::vector< std::string > dirs, media, audio, shows;
	std::error_code ec;
	for( fs::directory_iterator it( p, fs::directory_options::skip_permission_denied, ec ), end; !ec && it != end; it.increment( ec ) )
	{
		std::error_code e2;
		const std::string n = PathToU8( it->path().filename() );
		if( n.empty() || n[ 0 ] == '.' || n[ 0 ] == '$' )
			continue;
		if( it->is_directory( e2 ) )
			dirs.push_back( n );
		else if( IsImage( n ) || IsVideo( n ) )
			media.push_back( n );
		else if( IsAudio( n ) )
			audio.push_back( n );
	}
	auto less = []( const std::string& a, const std::string& b ) { return Lower( a ) < Lower( b ); };
	for( auto* v : { &dirs, &media, &audio } )
		std::sort( v->begin(), v->end(), less );
	j[ "sep" ]   = std::string( 1, (char)fs::path::preferred_separator );
	j[ "dirs" ]  = dirs;
	j[ "media" ] = media;
	j[ "audio" ] = audio;
	if( ec )
		j[ "error" ] = ec.message();
	return j;
}

// ---------------------------------------------------------------------------
// Show <-> panel
// ---------------------------------------------------------------------------

json ShowJson( PanelTarget* t )
{
	auto show        = t->PanelShow();
	const ShowData d = show->Get();
	const std::string ff = FindFfmpeg( d.ffmpeg );
	json j;
	j[ "name" ]     = d.name;
	j[ "readonly" ] = show->IsFolder();
	j[ "file" ]     = show->File();
	json media      = json::array();
	std::error_code ec;
	std::lock_guard< std::mutex > l( S().tm );
	for( auto& s : d.media )
	{
		json x = { { "p", s.path } };
		if( !s.fx.IsDefault() )
			x[ "fx" ] = { { "rot", s.fx.rot }, { "size", s.fx.size }, { "asp", kAspectKeys[ s.fx.aspect ] }, { "fh", s.fx.flipH }, { "fv", s.fx.flipV } };
		if( IsVideo( s.path ) )
			x[ "dur" ] = LengthOf( s.path, false, ff );
		if( !fs::is_regular_file( U8Path( s.path ), ec ) )
			x[ "missing" ] = true;
		auto z = S().sizes.find( s.path );
		if( z != S().sizes.end() )
			x[ "w" ] = z->second.first, x[ "h" ] = z->second.second;
		media.push_back( x );
	}
	json audio = json::array();
	for( auto& a : d.audio )
		audio.push_back( { { "p", a }, { "dur", LengthOf( a, true, ff ) } } );
	j[ "media" ]        = media;
	j[ "audio" ]        = audio;
	j[ "audio_device" ] = d.audioDevice;
	j[ "ffmpeg" ]       = d.ffmpeg;
	j[ "ffmpeg_found" ] = ff;
	j[ "conv" ] = { { "vbr", d.convVbr }, { "fps", d.convFps }, { "abr", d.convAbr }, { "asr", d.convAsr }, { "preset", d.convPreset } };
	return j;
}

void ApplyShow( Show& show, const json& j )
{
	// the panel's format -> the file's format -> the checks of ShowFromJson
	json f = json::parse( ShowToJson( show.Get() ) );
	if( j.contains( "media" ) )
	{
		f[ "media" ] = json::array();
		f[ "fx" ]    = json::object();
		for( auto& x : j.at( "media" ) )
		{
			f[ "media" ].push_back( x.at( "p" ) );
			if( x.contains( "fx" ) )
				f[ "fx" ][ x.at( "p" ).get< std::string >() ] = x[ "fx" ];
		}
	}
	for( const char* k : { "name", "audio", "audio_device", "ffmpeg", "conv_vbr", "conv_fps", "conv_abr", "conv_asr", "conv_preset" } )
		if( j.contains( k ) )
			f[ k ] = j[ k ];
	ShowData d;
	if( ShowFromJson( f.dump(), d ) )
		show.Edit( [ & ]( ShowData& s ) { s = d; } );
}

// ---------------------------------------------------------------------------
// Requests
// ---------------------------------------------------------------------------

Response Handle( const Request& q )
{
	Service& s = S();
	Response r;
	if( q.path == "/favicon.ico" )
	{
		r.status = 204;
		return r;
	}
	// only this computer's browser, on the page that the plugin opened: no other site, no DNS tricks
	auto host = q.headers.find( "host" );
	if( host == q.headers.end() || host->second != "127.0.0.1:" + std::to_string( s.port ) )
		return Error( 403, "host" );
	auto hk = q.headers.find( "x-key" );
	if( ( hk != q.headers.end() ? hk->second : q.Param( "k" ) ) != s.key || ( q.method == "POST" && hk == q.headers.end() ) )
		return Error( 403, "Open the panel from Resolume / Abre o painel a partir do Resolume" );

	if( q.path == "/" )
	{
		r.type = "text/html; charset=utf-8";
		auto ua = q.headers.find( "user-agent" );
		Log( "panel opened in the browser: %s", ua != q.headers.end() ? ua->second.substr( 0, 160 ).c_str() : "?" );
		r.body.assign( (const char*)kPanelHtml, kPanelHtmlSize );
		return r;
	}
	if( q.path == "/api/browse" )
	{
		json j;
		if( !q.Param( "path" ).empty() )
			j = Browse( q.Param( "path" ) );
		j[ "places" ] = Places();
		r.body        = Dump( j );
		return r;
	}
	if( q.path == "/api/devices" )
	{
		r.body = Dump( AudioPlayer::Devices() );
		return r;
	}
	if( q.path == "/api/thumb" )
		return ThumbResponse( q.Param( "path" ), std::atoi( q.Param( "s" ).c_str() ), FindFfmpeg( "" ) );

	std::unique_lock< std::mutex > lock( s.m );
	auto it = s.targets.find( std::atoi( q.Param( "i" ).c_str() ) );
	if( it == s.targets.end() )
	{
		if( s.targets.empty() )
			return Error( 410, "gone" );
		it = s.targets.begin();
	}
	PanelTarget* t = it->second;

	if( q.path == "/api/state" )
	{
		json j           = t->PanelStatus();
		j[ "i" ]         = it->first;
		j[ "instances" ] = json::array();
		for( auto& kv : s.targets )
			j[ "instances" ].push_back( { { "i", kv.first }, { "name", kv.second->PanelName() } } );
		std::string rev;
		{
			std::lock_guard< std::mutex > l( s.tm );
			rev = std::to_string( t->PanelRevision() ) + "." + std::to_string( LengthsVersion() ) + "." + std::to_string( s.sizes.size() ) + "." + t->PanelShow()->File();
		}
		j[ "rev" ] = rev;
		if( q.Param( "r" ) != rev )
			j[ "show" ] = ShowJson( t );
		auto c      = t->converter.Get();
		j[ "conv" ] = { { "state", c.state }, { "done", c.done }, { "eta", c.eta }, { "file", c.file }, { "error", c.error } };
		r.body      = Dump( j );
		return r;
	}
	if( q.path == "/api/export" )
	{
		r.body  = ShowToJson( t->PanelShow()->Get() );
		r.extra = "Content-Disposition: attachment; filename=\"slideshow.json\"\r\n";
		return r;
	}
	if( q.method != "POST" )
		return Error( 404, "not found" );
	if( q.path == "/api/import" )
	{
		ShowData d;
		if( !ShowFromJson( q.body, d ) )
			return Error( 400, "format" );
		t->PanelShow()->Edit( [ & ]( ShowData& cur ) {
			cur.media = d.media;
			cur.audio = d.audio;
			if( !d.name.empty() )
				cur.name = d.name;
		} );
		r.body = "{}";
		return r;
	}
	json j = json::parse( q.body, nullptr, false );
	if( j.is_discarded() || !j.is_object() )
		return Error( 400, "json" );
	if( q.path == "/api/show" )
		ApplyShow( *t->PanelShow(), j );
	else if( q.path == "/api/cmd" )
		t->PanelCommand( j.at( "cmd" ).get< std::string >(), j.value( "value", json() ) );
	else if( q.path == "/api/option" )
		t->PanelOption( j.at( "key" ).get< std::string >(), j.at( "value" ) );
	else if( q.path == "/api/convert" )
	{
		if( j.value( "cancel", false ) )
			t->converter.Cancel();
		else
			t->converter.Start( t->PanelJob() );
	}
	else if( q.path == "/api/reveal" )
	{
		auto c = t->converter.Get();
		if( !c.file.empty() )
			RevealFile( c.file );
	}
	else
		return Error( 404, "not found" );
	r.body = "{}";
	return r;
}

// ---------------------------------------------------------------------------
// HTTP
// ---------------------------------------------------------------------------

bool SendAll( sock_t s, const char* p, size_t n )
{
	while( n )
	{
		int k = (int)send( s, p, (int)std::min< size_t >( n, 1 << 20 ), MSG_NOSIGNAL );
		if( k <= 0 )
			return false;
		p += k, n -= (size_t)k;
	}
	return true;
}

// files dropped on the page: the browser does not tell where they are, so a copy is kept
Response Upload( sock_t s, const Request& q, std::string first, unsigned long long size )
{
	std::string name = PathToU8( U8Path( q.Param( "name" ) ).filename() );
	for( char& c : name )
		if( std::strchr( "\\/:*?\"<>|", c ) || (unsigned char)c < 32 )
			c = '_';
	if( !IsImage( name ) && !IsVideo( name ) && !IsAudio( name ) )
		return Error( 400, "type" );
	const fs::path dir = U8Path( DataDir() ) / "Media";
	std::error_code ec;
	fs::create_directories( dir, ec );
	fs::path dst = dir / U8Path( name );
	for( int n = 2; fs::exists( dst, ec ); ++n )
		dst = dir / U8Path( PathToU8( U8Path( name ).stem() ) + " (" + std::to_string( n ) + ")" + PathToU8( U8Path( name ).extension() ) );
	fs::path tmp = dst;
	tmp += ".part";
#ifdef _WIN32
	FILE* f = _wfopen( tmp.c_str(), L"wb" );
#else
	FILE* f = std::fopen( tmp.c_str(), "wb" );
#endif
	if( !f )
		return Error( 500, "write" );
	bool ok                = std::fwrite( first.data(), 1, first.size(), f ) == first.size();
	unsigned long long got = first.size();
	std::vector< char > buf( 1 << 18 );
	while( ok && got < size && S().run )
	{
		int n = (int)recv( s, buf.data(), (int)std::min< unsigned long long >( buf.size(), size - got ), 0 );
		ok    = n > 0 && std::fwrite( buf.data(), 1, (size_t)n, f ) == (size_t)n;
		got += n > 0 ? (unsigned)n : 0;
	}
	ok = std::fclose( f ) == 0 && ok && got == size;
	if( ok )
		fs::rename( tmp, dst, ec );
	if( !ok || ec )
	{
		fs::remove( tmp, ec );
		return Error( 500, "write" );
	}
	Response r;
	r.body = Dump( { { "path", PathToU8( dst ) } } );
	return r;
}

void Serve( sock_t s )
{
#ifdef _WIN32
	DWORD tv = 5000;
	setsockopt( s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof( tv ) );
	setsockopt( s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof( tv ) );
#else
	timeval tv{ 5, 0 };
	setsockopt( s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof( tv ) );
	setsockopt( s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof( tv ) );
#	ifdef SO_NOSIGPIPE
	int one = 1;
	setsockopt( s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof( one ) );
#	endif
#endif
	std::string buf;
	char tmp[ 16384 ];
	size_t he;
	while( ( he = buf.find( "\r\n\r\n" ) ) == buf.npos )
	{
		int n = buf.size() > 65536 ? 0 : (int)recv( s, tmp, sizeof( tmp ), 0 );
		if( n <= 0 )
			return;
		buf.append( tmp, (size_t)n );
	}
	Request q;
	size_t p = buf.find( "\r\n" );
	{
		const std::string line = buf.substr( 0, p );
		size_t a = line.find( ' ' ), b = line.find( ' ', a + 1 );
		if( a == line.npos || b == line.npos )
			return;
		q.method           = line.substr( 0, a );
		std::string target = line.substr( a + 1, b - a - 1 );
		size_t m           = target.find( '?' );
		q.path             = target.substr( 0, m );
		if( m != target.npos )
			q.query = target.substr( m + 1 );
	}
	while( p < he )
	{
		size_t e         = buf.find( "\r\n", p + 2 );
		std::string line = buf.substr( p + 2, e - p - 2 );
		size_t c         = line.find( ':' );
		if( c != line.npos )
		{
			size_t v = line.find_first_not_of( ' ', c + 1 );
			q.headers[ Lower( line.substr( 0, c ) ) ] = v == line.npos ? "" : line.substr( v );
		}
		p = e;
	}
	const unsigned long long size = q.headers.count( "content-length" ) ? std::strtoull( q.headers[ "content-length" ].c_str(), nullptr, 10 ) : 0;
	std::string rest              = buf.substr( he + 4 );
	Response r;
	try
	{
		if( q.path == "/api/upload" )
		{
			const bool allowed = q.method == "POST" && q.headers[ "host" ] == "127.0.0.1:" + std::to_string( S().port ) && q.headers[ "x-key" ] == S().key;
			r                  = allowed && rest.size() <= size ? Upload( s, q, rest, size ) : Error( 403, "key" );
		}
		else if( size > 64u << 20 )
			r = Error( 413, "size" );
		else
		{
			while( rest.size() < size )
			{
				int n = (int)recv( s, tmp, sizeof( tmp ), 0 );
				if( n <= 0 )
					return;
				rest.append( tmp, (size_t)n );
			}
			q.body = rest;
			r      = Handle( q );
		}
	}
	catch( const std::exception& e )
	{
		r = Error( 400, e.what() );
	}
	std::string head = "HTTP/1.1 " + std::to_string( r.status ) + ( r.status < 300 ? " OK" : " Error" ) + "\r\nContent-Type: " + r.type +
	                   "\r\nContent-Length: " + std::to_string( r.body.size() ) +
	                   "\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n" +
	                   ( r.extra.find( "Cache-Control" ) == r.extra.npos ? "Cache-Control: no-store\r\n" : "" ) + r.extra + "\r\n";
	if( SendAll( s, head.data(), head.size() ) )
		SendAll( s, r.body.data(), r.body.size() );
}

void Accept()
{
	Service& s = S();
	while( s.run )
	{
#ifdef _WIN32
		fd_set set;
		FD_ZERO( &set );
		FD_SET( s.listen, &set );
		timeval tv{ 0, 200000 };
		if( select( 0, &set, nullptr, nullptr, &tv ) <= 0 )
			continue;
#else
		// not select(): it cannot take descriptors above 1023, and Resolume may have more files open than that
		pollfd pf{ s.listen, POLLIN, 0 };
		if( poll( &pf, 1, 200 ) <= 0 )
			continue;
#endif
		sock_t c = accept( s.listen, nullptr, nullptr );
		if( c == kBadSock )
			continue;
#ifndef _WIN32
		fcntl( c, F_SETFD, FD_CLOEXEC );
#endif
		std::lock_guard< std::mutex > l( s.qm );
		s.queue.push_back( c );
		s.qcv.notify_one();
	}
}

void Work()
{
	MediaThread com;
	Service& s = S();
	for( ;; )
	{
		sock_t c;
		{
			std::unique_lock< std::mutex > l( s.qm );
			s.qcv.wait( l, [ & ]() { return !s.run || !s.queue.empty(); } );
			if( !s.run )
				return;
			c = s.queue.front();
			s.queue.pop_front();
		}
		Serve( c );
#ifdef _WIN32
		shutdown( c, SD_SEND );
#else
		shutdown( c, SHUT_WR );
#endif
		CloseSock( c );
	}
}

bool StartServer()
{
	Service& s = S();
	if( s.run )
		return true;
#ifdef _WIN32
	WSADATA wsa;
	WSAStartup( MAKEWORD( 2, 2 ), &wsa );
#endif
	s.listen = socket( AF_INET, SOCK_STREAM, 0 );
	sockaddr_in a{};
	a.sin_family = AF_INET;
	a.sin_port   = 0;// any free port
	inet_pton( AF_INET, "127.0.0.1", &a.sin_addr );
	socklen_t len = sizeof( a );
	if( s.listen == kBadSock || bind( s.listen, (sockaddr*)&a, sizeof( a ) ) != 0 || ::listen( s.listen, 16 ) != 0 ||
	    getsockname( s.listen, (sockaddr*)&a, &len ) != 0 )
	{
		Log( "the panel's server could not start" );
		if( s.listen != kBadSock )
			CloseSock( s.listen );
		s.listen = kBadSock;
		return false;
	}
#ifndef _WIN32
	fcntl( s.listen, F_SETFD, FD_CLOEXEC );
#endif
	s.port = ntohs( a.sin_port );
	s.key.clear();
	std::random_device rd;
	for( int i = 0; i < 32; ++i )
		s.key += "0123456789abcdefghijklmnopqrstuv"[ rd() & 31 ];
	s.run = true;
	s.threads.emplace_back( Accept );
	for( int i = 0; i < 6; ++i )
		s.threads.emplace_back( Work );
	Log( "panel on http://127.0.0.1:%d", s.port );
	return true;
}

void StopServer()
{
	Service& s = S();
	if( !s.run )
		return;
	{
		std::lock_guard< std::mutex > l( s.qm );
		s.run = false;
	}
	s.qcv.notify_all();
	for( auto& t : s.threads )
		t.join();
	s.threads.clear();
	for( sock_t c : s.queue )
		CloseSock( c );
	s.queue.clear();
	CloseSock( s.listen );
	s.listen = kBadSock;
}
}// namespace

int PanelRegister( PanelTarget* t )
{
	std::lock_guard< std::mutex > l( S().m );
	S().targets[ ++S().ids ] = t;
	return S().ids;
}

void PanelUnregister( int id )
{
	bool last;
	{
		std::lock_guard< std::mutex > l( S().m );
		S().targets.erase( id );
		last = S().targets.empty();
	}
	std::lock_guard< std::mutex > g( S().life );
	if( last )
		StopServer();
}

std::string PanelUrl( int id )
{
	std::lock_guard< std::mutex > g( S().life );
	if( !StartServer() )
		return {};
	return "http://127.0.0.1:" + std::to_string( S().port ) + "/?k=" + S().key + "&i=" + std::to_string( id );
}

void WritePanelShortcut( const std::string& url )
{
	std::string u;
	for( char c : url )
		u += c == '&' ? std::string( "&amp;" ) : std::string( 1, c );
	const fs::path p = U8Path( DataDir() ) / "Painel - Panel.html";
	WriteFileAtomic( PathToU8( p ), "<!DOCTYPE html><meta charset=\"utf-8\"><title>Slideshow Arena</title><meta http-equiv=\"refresh\" content=\"0;url=" + u +
	                                    "\"><a href=\"" + u + "\">Slideshow Arena</a>\n" );
#ifndef _WIN32
	std::error_code ec;
	fs::permissions( p, fs::perms::owner_read | fs::perms::owner_write, ec );// it holds the key of the session
#endif
}

}// namespace ssa
