#include "ChildProcess.h"
#include "Platform.h"
#include <cstdlib>
#include <filesystem>
#ifdef _WIN32
#	include <windows.h>
#else
#	include <csignal>
#	include <fcntl.h>
#	include <spawn.h>
#	include <sys/wait.h>
#	include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace ssa
{
Process::~Process()
{
	Kill();
	Wait();
}

bool Process::ReadAll( void* buf, size_t size )
{
	size_t got = 0;
	while( got < size )
	{
		int n = Read( (char*)buf + got, (int)std::min< size_t >( size - got, 1 << 20 ) );
		if( n <= 0 )
			return false;
		got += (size_t)n;
	}
	return true;
}

#ifdef _WIN32
static std::wstring Wide( const std::string& s )
{
	int n = MultiByteToWideChar( CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0 );
	std::wstring w( (size_t)n, 0 );
	MultiByteToWideChar( CP_UTF8, 0, s.data(), (int)s.size(), &w[ 0 ], n );
	return w;
}

// quoting rules of CommandLineToArgvW
static void AppendArg( std::wstring& cmd, const std::wstring& a )
{
	if( !cmd.empty() )
		cmd += L' ';
	cmd += L'"';
	size_t slashes = 0;
	for( wchar_t c : a )
	{
		if( c == L'\\' )
		{
			++slashes;
			continue;
		}
		cmd.append( c == L'"' ? slashes * 2 + 1 : slashes, L'\\' );
		slashes = 0;
		cmd += c;
	}
	cmd.append( slashes * 2, L'\\' );
	cmd += L'"';
}

bool Process::Start( const std::vector< std::string >& args, Capture what )
{
	std::wstring cmd;
	for( auto& a : args )
		AppendArg( cmd, Wide( a ) );
	if( cmd.size() > 32000 )
	{
		Log( "command line too long (%d)", (int)cmd.size() );
		return false;
	}
	SECURITY_ATTRIBUTES sa{ sizeof( sa ), nullptr, TRUE };
	HANDLE rd = nullptr, wr = nullptr;
	if( !CreatePipe( &rd, &wr, &sa, 1 << 20 ) )
		return false;
	SetHandleInformation( rd, HANDLE_FLAG_INHERIT, 0 );
	HANDLE nul = CreateFileW( L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr );

	// only these two handles are inherited (Resolume may be starting other programs at the same time)
	HANDLE inherit[ 2 ] = { wr, nul };
	SIZE_T attrSize     = 0;
	InitializeProcThreadAttributeList( nullptr, 1, 0, &attrSize );
	std::vector< char > attrBuf( attrSize );
	auto* attrs = (LPPROC_THREAD_ATTRIBUTE_LIST)attrBuf.data();
	STARTUPINFOEXW si{};
	si.StartupInfo.cb         = sizeof( si );
	si.StartupInfo.dwFlags    = STARTF_USESTDHANDLES;
	si.StartupInfo.hStdInput  = nul;
	si.StartupInfo.hStdOutput = what == CaptureOut ? wr : nul;
	si.StartupInfo.hStdError  = what == CaptureErr ? wr : nul;
	PROCESS_INFORMATION pi{};
	bool ok = false;
	if( InitializeProcThreadAttributeList( attrs, 1, 0, &attrSize ) )
	{
		UpdateProcThreadAttribute( attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof( inherit ), nullptr, nullptr );
		si.lpAttributeList = attrs;
		ok = CreateProcessW( nullptr, &cmd[ 0 ], nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr,
		                     nullptr, &si.StartupInfo, &pi ) != 0;
		DeleteProcThreadAttributeList( attrs );
	}
	CloseHandle( wr );
	CloseHandle( nul );
	if( !ok )
	{
		Log( "could not start %s (error %lu)", args[ 0 ].c_str(), GetLastError() );
		CloseHandle( rd );
		return false;
	}
	CloseHandle( pi.hThread );
	proc = pi.hProcess;
	pipe = rd;
	return true;
}

int Process::Read( void* buf, int size )
{
	DWORD n = 0;
	if( !pipe || !::ReadFile( (HANDLE)pipe, buf, (DWORD)size, &n, nullptr ) )
		return 0;
	return (int)n;
}

void Process::Kill()
{
	if( proc )
		TerminateProcess( (HANDLE)proc, 1 );
}

int Process::Wait()
{
	if( proc )
	{
		WaitForSingleObject( (HANDLE)proc, INFINITE );
		DWORD c = 1;
		GetExitCodeProcess( (HANDLE)proc, &c );
		code = (int)c;
	}
	Close();
	return code;
}

void Process::Close()
{
	if( pipe )
		CloseHandle( (HANDLE)pipe );
	if( proc )
		CloseHandle( (HANDLE)proc );
	pipe = proc = nullptr;
}
#else
bool Process::Start( const std::vector< std::string >& args, Capture what )
{
	int fds[ 2 ];
	if( ::pipe( fds ) != 0 )
		return false;
	fcntl( fds[ 0 ], F_SETFD, FD_CLOEXEC );
	fcntl( fds[ 1 ], F_SETFD, FD_CLOEXEC );
	posix_spawn_file_actions_t fa;
	posix_spawn_file_actions_init( &fa );
	posix_spawn_file_actions_addopen( &fa, 0, "/dev/null", O_RDONLY, 0 );
	posix_spawn_file_actions_adddup2( &fa, fds[ 1 ], what == CaptureOut ? 1 : 2 );
	posix_spawn_file_actions_addopen( &fa, what == CaptureOut ? 2 : 1, "/dev/null", O_WRONLY, 0 );
	posix_spawnattr_t at;
	posix_spawnattr_init( &at );
	short flags = POSIX_SPAWN_SETSIGMASK;
	sigset_t none;
	sigemptyset( &none );
	posix_spawnattr_setsigmask( &at, &none );
#	ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
	flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#	endif
	posix_spawnattr_setflags( &at, flags );
	std::vector< char* > av;
	for( auto& a : args )
		av.push_back( const_cast< char* >( a.c_str() ) );
	av.push_back( nullptr );
	pid_t p = -1;
	int rc  = posix_spawnp( &p, av[ 0 ], &fa, &at, av.data(), environ );
	posix_spawn_file_actions_destroy( &fa );
	posix_spawnattr_destroy( &at );
	close( fds[ 1 ] );
	if( rc != 0 )
	{
		Log( "could not start %s (error %d)", args[ 0 ].c_str(), rc );
		close( fds[ 0 ] );
		return false;
	}
	pid  = (int)p;
	pipe = fds[ 0 ];
	return true;
}

int Process::Read( void* buf, int size )
{
	if( pipe < 0 )
		return 0;
	ssize_t n;
	do
		n = ::read( pipe, buf, (size_t)size );
	while( n < 0 && errno == EINTR );
	return (int)n;
}

void Process::Kill()
{
	if( pid > 0 )
		::kill( pid, SIGKILL );
}

int Process::Wait()
{
	if( pid > 0 )
	{
		int st = 0;
		pid_t r;
		do
			r = waitpid( pid, &st, 0 );
		while( r < 0 && errno == EINTR );
		code = r > 0 && WIFEXITED( st ) ? WEXITSTATUS( st ) : 1;
	}
	Close();
	return code;
}

void Process::Close()
{
	if( pipe >= 0 )
		close( pipe );
	pipe = -1;
	pid  = -1;
}
#endif

std::string FindFfmpeg( const std::string& configured )
{
	std::error_code ec;
	if( !configured.empty() )
		return fs::is_regular_file( U8Path( configured ), ec ) ? configured : std::string();
	std::vector< fs::path > dirs = { U8Path( DataDir() ) };
#ifdef _WIN32
	const char* exe = "ffmpeg.exe";
	std::vector< wchar_t > buf( 32768 );
	DWORD n = GetEnvironmentVariableW( L"PATH", buf.data(), (DWORD)buf.size() );
	std::wstring path( buf.data(), n < buf.size() ? n : 0 );
	const wchar_t sep = L';';
#else
	const char* exe = "ffmpeg";
	const char* env = std::getenv( "PATH" );
	std::string path( env ? env : "" );
	const char sep = ':';
#endif
	for( size_t a = 0; a < path.size(); )
	{
		size_t b = path.find( sep, a );
		if( b == path.npos )
			b = path.size();
		if( b > a )
			dirs.push_back( fs::path( path.substr( a, b - a ) ) );
		a = b + 1;
	}
#ifndef _WIN32
	// programs started from the Finder do not get the Terminal's PATH
	dirs.push_back( "/opt/homebrew/bin" );
	dirs.push_back( "/usr/local/bin" );
#endif
	for( auto& d : dirs )
		if( d.is_absolute() && fs::is_regular_file( d / exe, ec ) )
			return PathToU8( d / exe );
	return {};
}

}// namespace ssa
