#include "Platform.h"
#include "ChildProcess.h"
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <mutex>

#ifdef _WIN32
#	include <windows.h>
#	include <shellapi.h>
#	include <shlobj.h>
#endif

namespace fs = std::filesystem;

namespace ssa
{
fs::path U8Path( const std::string& s )
{
	return fs::u8path( s );
}

std::string PathToU8( const fs::path& p )
{
	auto s = p.u8string();
	return std::string( s.begin(), s.end() );
}

static fs::path LogPath()
{
#ifdef _WIN32
	wchar_t buf[ MAX_PATH ];
	DWORD n = GetTempPathW( MAX_PATH, buf );
	fs::path dir = n ? fs::path( buf ) : fs::path( L"." );
	return dir / L"SlideshowArena.log";
#elif defined( __APPLE__ )
	const char* home = std::getenv( "HOME" );
	return fs::path( home ? home : "/tmp" ) / "Library/Logs/SlideshowArena.log";
#else
	return fs::path( "/tmp/SlideshowArena.log" );
#endif
}

void Log( const char* fmt, ... )
{
	static std::mutex m;
	std::lock_guard< std::mutex > lock( m );
	static bool first = true;
	fs::path p        = LogPath();
	std::error_code ec;
	if( first && fs::exists( p, ec ) && fs::file_size( p, ec ) > 512 * 1024 )
		fs::remove( p, ec );
	first = false;
#ifdef _WIN32
	FILE* f = _wfopen( p.c_str(), L"a" );
#else
	FILE* f = std::fopen( p.c_str(), "a" );
#endif
	if( !f )
		return;
	std::time_t t = std::time( nullptr );
	char ts[ 32 ];
	std::strftime( ts, sizeof( ts ), "%Y-%m-%d %H:%M:%S", std::localtime( &t ) );
	std::fprintf( f, "[%s] ", ts );
	va_list ap;
	va_start( ap, fmt );
	std::vfprintf( f, fmt, ap );
	va_end( ap );
	std::fputc( '\n', f );
	std::fclose( f );
}

bool ReadFile( const std::string& path, std::vector< unsigned char >& out )
{
	out.clear();
#ifdef _WIN32
	FILE* f = _wfopen( U8Path( path ).c_str(), L"rb" );
#else
	FILE* f = std::fopen( path.c_str(), "rb" );
#endif
	if( !f )
		return false;
	std::fseek( f, 0, SEEK_END );
	long n = std::ftell( f );
	std::fseek( f, 0, SEEK_SET );
	if( n <= 0 || n > 200 * 1024 * 1024 )
	{
		std::fclose( f );
		return false;
	}
	out.resize( (size_t)n );
	bool ok = std::fread( out.data(), 1, out.size(), f ) == out.size();
	std::fclose( f );
	return ok;
}

bool WriteFileAtomic( const std::string& path, const std::string& data )
{
	fs::path p = U8Path( path ), tmp = U8Path( path + ".tmp" );
#ifdef _WIN32
	FILE* f = _wfopen( tmp.c_str(), L"wb" );
#else
	FILE* f = std::fopen( tmp.c_str(), "wb" );
#endif
	if( !f )
		return false;
	bool ok = std::fwrite( data.data(), 1, data.size(), f ) == data.size();
	ok      = std::fclose( f ) == 0 && ok;
	std::error_code ec;
	if( ok )
		fs::rename( tmp, p, ec );
	return ok && !ec;
}

std::string NormalizeName( const std::string& s )
{
	std::string r;
	for( unsigned char c : s )
	{
		if( c >= 'A' && c <= 'Z' )
			r += (char)( c - 'A' + 'a' );
		else if( ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) )
			r += (char)c;
	}
	return r;
}

static bool IsFontFile( const fs::path& p )
{
	std::string e = NormalizeName( PathToU8( p.extension() ) );
	return e == "ttf" || e == "otf" || e == "ttc";
}

static void ScanDir( const fs::path& dir, std::vector< SystemFont >& out )
{
	std::error_code ec;
	if( !fs::is_directory( dir, ec ) )
		return;
	fs::recursive_directory_iterator it( dir, fs::directory_options::skip_permission_denied, ec ), end;
	for( ; !ec && it != end; it.increment( ec ) )
	{
		if( it.depth() > 4 )
		{
			it.disable_recursion_pending();
			continue;
		}
		if( it->is_regular_file( ec ) && IsFontFile( it->path() ) )
			out.push_back( { PathToU8( it->path().stem() ), PathToU8( it->path() ) } );
	}
}

#ifdef _WIN32
static std::string W2U( const std::wstring& w )
{
	if( w.empty() )
		return {};
	int n = WideCharToMultiByte( CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr );
	std::string s( (size_t)n, '\0' );
	WideCharToMultiByte( CP_UTF8, 0, w.c_str(), (int)w.size(), &s[ 0 ], n, nullptr, nullptr );
	return s;
}

static void ScanRegistry( HKEY root, const fs::path& fontsDir, std::vector< SystemFont >& out )
{
	HKEY key;
	if( RegOpenKeyExW( root, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0, KEY_READ, &key ) != ERROR_SUCCESS )
		return;
	for( DWORD i = 0;; ++i )
	{
		wchar_t name[ 512 ];
		wchar_t data[ 1024 ];
		DWORD nameLen = 512, dataLen = sizeof( data ), type = 0;
		LONG r        = RegEnumValueW( key, i, name, &nameLen, nullptr, &type, (LPBYTE)data, &dataLen );
		if( r == ERROR_NO_MORE_ITEMS )
			break;
		if( r != ERROR_SUCCESS || type != REG_SZ )
			continue;
		data[ std::min< DWORD >( dataLen / sizeof( wchar_t ), 1023 ) ] = 0;
		std::wstring n( name, nameLen );
		for( const wchar_t* suffix : { L" (TrueType)", L" (OpenType)", L" (All res)" } )
		{
			size_t pos = n.find( suffix );
			if( pos != std::wstring::npos )
				n.erase( pos );
		}
		fs::path file( data );
		if( file.is_relative() )
			file = fontsDir / file;
		if( !IsFontFile( file ) )
			continue;
		// "Cambria & Cambria Math" -> two entries
		size_t start = 0;
		while( true )
		{
			size_t amp       = n.find( L" & ", start );
			std::wstring one = n.substr( start, amp == std::wstring::npos ? std::wstring::npos : amp - start );
			out.push_back( { W2U( one ), PathToU8( file ) } );
			if( amp == std::wstring::npos )
				break;
			start = amp + 3;
		}
		out.push_back( { PathToU8( file.stem() ), PathToU8( file ) } );
	}
	RegCloseKey( key );
}
#endif

const std::vector< SystemFont >& ListSystemFonts()
{
	static std::vector< SystemFont > fonts;
	static std::once_flag once;
	std::call_once( once, []() {
#ifdef _WIN32
		wchar_t win[ MAX_PATH ];
		UINT n           = GetWindowsDirectoryW( win, MAX_PATH );
		fs::path fontDir = fs::path( n ? win : L"C:\\Windows" ) / L"Fonts";
		ScanRegistry( HKEY_LOCAL_MACHINE, fontDir, fonts );
		const char* local = std::getenv( "LOCALAPPDATA" );
		fs::path userFonts = local ? U8Path( local ) / "Microsoft/Windows/Fonts" : fs::path();
		ScanRegistry( HKEY_CURRENT_USER, userFonts, fonts );
		if( fonts.empty() )
			ScanDir( fontDir, fonts );
#elif defined( __APPLE__ )
		const char* home = std::getenv( "HOME" );
		if( home )
			ScanDir( fs::path( home ) / "Library/Fonts", fonts );
		ScanDir( "/Library/Fonts", fonts );
		ScanDir( "/System/Library/Fonts", fonts );
		ScanDir( "/System/Library/AssetsV2/com_apple_MobileAsset_Font7", fonts );
#else
		const char* home = std::getenv( "HOME" );
		if( home )
			ScanDir( fs::path( home ) / ".fonts", fonts );
		ScanDir( "/usr/share/fonts", fonts );
		ScanDir( "/usr/local/share/fonts", fonts );
#endif
		Log( "%d system font entries", (int)fonts.size() );
	} );
	return fonts;
}

std::string FindFontFile( const std::string& query )
{
	if( query.empty() )
		return {};
	std::error_code ec;
	if( ( query.find( '/' ) != std::string::npos || query.find( '\\' ) != std::string::npos ) && fs::exists( U8Path( query ), ec ) )
		return query;

	const std::string q = NormalizeName( query );
	if( q.empty() )
		return {};
	const auto& fonts = ListSystemFonts();
	// 1) exact name
	for( const auto& f : fonts )
		if( NormalizeName( f.name ) == q )
			return f.path;
	// 2) the query starts with a font name ("Helvetica Neue Light" -> HelveticaNeue.ttc); longest wins.
	//    Face selection inside collections is done by the font loader.
	const SystemFont* best = nullptr;
	size_t bestLen         = 0;
	for( const auto& f : fonts )
	{
		std::string n = NormalizeName( f.name );
		bool collection = NormalizeName( PathToU8( U8Path( f.path ).extension() ) ) == "ttc";
		if( collection && n.size() >= 4 && q.compare( 0, n.size(), n ) == 0 && n.size() > bestLen )
			best = &f, bestLen = n.size();
	}
	if( best )
		return best->path;
	// 3) a font name starts with the query ("Bahn" -> Bahnschrift); shortest wins.
	bestLen = (size_t)-1;
	for( const auto& f : fonts )
	{
		std::string n = NormalizeName( f.name );
		if( n.compare( 0, q.size(), q ) == 0 && n.size() < bestLen )
			best = &f, bestLen = n.size();
	}
	if( best )
		return best->path;
	// 4) contains
	for( const auto& f : fonts )
	{
		std::string n = NormalizeName( f.name );
		if( q.size() >= 3 && n.find( q ) != std::string::npos && n.size() < bestLen )
			best = &f, bestLen = n.size();
	}
	return best ? best->path : std::string();
}

static double TimeScale()
{
	static double s = []() {
		const char* e = std::getenv( "SSA_TIME_SCALE" );
		double v      = e ? std::atof( e ) : 1.0;
		return v > 0 ? v : 1.0;
	}();
	return s;
}

// Test hook: with SSA_FRAME_DT set, every call to FrameClock() advances the plugin's clock by
// exactly that many seconds (deterministic renders in the offscreen test host).
static double FixedFrameDt()
{
	static double d = []() {
		const char* e = std::getenv( "SSA_FRAME_DT" );
		return e ? std::atof( e ) : 0.0;
	}();
	return d;
}
static double gVirtualTime = 0;

double FrameClock()
{
	if( FixedFrameDt() > 0 )
		return gVirtualTime += FixedFrameDt();
	return NowSteady();
}

double NowSteady()
{
	using namespace std::chrono;
	static const auto t0 = steady_clock::now();
	return duration< double >( steady_clock::now() - t0 ).count() * TimeScale();
}

double NowEpoch()
{
	using namespace std::chrono;
	static const double base    = duration< double >( system_clock::now().time_since_epoch() ).count();
	static const double steady0 = NowSteady();
	if( FixedFrameDt() > 0 )
		return base + gVirtualTime;
	if( TimeScale() != 1.0 )
		return base + ( NowSteady() - steady0 );
	return duration< double >( system_clock::now().time_since_epoch() ).count();
}

std::string DataDir()
{
	static std::string cached;
	static std::mutex m;
	std::lock_guard< std::mutex > lock( m );
	if( !cached.empty() )
		return cached;
	fs::path dir;
	if( const char* e = std::getenv( "SSA_DATA_DIR" ) )
		dir = U8Path( e );
	else
	{
#ifdef _WIN32
		PWSTR docs = nullptr;
		if( SUCCEEDED( SHGetKnownFolderPath( FOLDERID_Documents, 0, nullptr, &docs ) ) && docs )
		{
			dir = fs::path( docs ) / L"SlideshowArena";
			CoTaskMemFree( docs );
		}
		else
			dir = fs::path( L"." ) / L"SlideshowArena";
#else
		const char* home = std::getenv( "HOME" );
		dir              = fs::path( home ? home : "/tmp" ) / "Documents" / "SlideshowArena";
#endif
	}
	std::error_code ec;
	fs::create_directories( dir, ec );
	cached = PathToU8( dir );
	return cached;
}

void RevealFile( const std::string& path )
{
#ifdef _WIN32
	std::wstring args = L"/select,\"" + U8Path( path ).wstring() + L"\"";
	ShellExecuteW( nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL );
#elif defined( __APPLE__ )
	Process p;
	if( p.Start( { "/usr/bin/open", "-R", path }, Process::CaptureOut ) )
		p.Wait();
#else
	(void)path;
#endif
}

void OpenUrl( const std::string& url )
{
	if( url.rfind( "http://", 0 ) != 0 && url.rfind( "https://", 0 ) != 0 )
		return;
	if( const char* e = std::getenv( "SSA_PANEL_FILE" ) )// tests: the address goes to a file instead of the browser
	{
		WriteFileAtomic( e, url );
		return;
	}
#ifdef _WIN32
	int n = MultiByteToWideChar( CP_UTF8, 0, url.c_str(), -1, nullptr, 0 );
	std::wstring w( n, 0 );
	MultiByteToWideChar( CP_UTF8, 0, url.c_str(), -1, &w[ 0 ], n );
	ShellExecuteW( nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL );
#elif defined( __APPLE__ )
	const int err = MacOpenUrl( url );
	if( err == 0 )
	{
		Log( "browser asked to open the panel" );
		return;
	}
	Log( "Launch Services could not open the browser (error %d), trying /usr/bin/open", err );
	Process p;
	if( !p.Start( { "/usr/bin/open", url }, Process::CaptureErr ) )
		return;
	std::string text;
	char buf[ 512 ];
	for( int n; ( n = p.Read( buf, sizeof( buf ) ) ) > 0; )
		text.append( buf, (size_t)n );
	const int rc = p.Wait();
	Log( "/usr/bin/open: exit code %d %s", rc, text.c_str() );
#else
	std::string cmd = "xdg-open '" + url + "' >/dev/null 2>&1 &";
	if( url.find( '\'' ) == std::string::npos )
		if( std::system( cmd.c_str() ) != 0 ) Log( "could not open %s", url.c_str() );
#endif
}

}// namespace ssa
