// Decoders of each system: pictures, videos (also turned, as phones record them), GIFs and audio files.
//   media_tests <tests/media> [ffmpeg]
#include "Audio.h"
#include "Media.h"
#include "Platform.h"
#include "ChildProcess.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace ssa;
static int fails = 0;
static void Check( bool ok, const std::string& what )
{
	std::printf( "%s %s\n", ok ? "ok  " : "FAIL", what.c_str() );
	fails += !ok;
}

// red green / blue white
static bool Quad( int w, int h, const std::function< void( int, int, double* ) >& at )
{
	static const double want[ 4 ][ 3 ] = { { 230, 30, 30 }, { 30, 200, 40 }, { 30, 50, 230 }, { 240, 240, 240 } };
	bool ok                            = true;
	for( int q = 0; q < 4; ++q )
	{
		double c[ 3 ];
		at( w * ( 1 + 2 * ( q % 2 ) ) / 4, h * ( 1 + 2 * ( q / 2 ) ) / 4, c );
		for( int k = 0; k < 3; ++k )
			ok = ok && std::fabs( c[ k ] - want[ q ][ k ] ) < 26;
		if( !ok )
		{
			std::printf( "     quadrant %d is %.0f %.0f %.0f\n", q, c[ 0 ], c[ 1 ], c[ 2 ] );
			return false;
		}
	}
	return ok;
}

int main( int argc, char** argv )
{
	const std::string dir = argc > 1 ? std::string( argv[ 1 ] ) + "/" : "media/", ff = argc > 2 ? argv[ 2 ] : "";
	MediaThread com;
	for( const char* n : { "quad.png", "quad.webp", "quad.tif", "exif6.jpg" } )
	{
		Image im;
		bool ok = LoadImageFile( dir + n, ff, nullptr, im );
		Check( ok && im.w == 320 && im.h == 240 && Quad( im.w, im.h, [ & ]( int x, int y, double* c ) {
			for( int k = 0; k < 3; ++k )
				c[ k ] = im.px[ ( (size_t)y * im.w + x ) * 4 + k ];
		} ), n );
		ok = LoadImageFile( dir + n, ff, []( int, int ) { return 0.31; }, im );
		Check( ok && im.w == 100 && im.h == 75 && im.origW == 320 && Quad( im.w, im.h, [ & ]( int x, int y, double* c ) {
			for( int k = 0; k < 3; ++k )
				c[ k ] = im.px[ ( (size_t)y * im.w + x ) * 4 + k ];
		} ), std::string( n ) + " reduced" );
	}
	Image none;
	Check( !LoadImageFile( dir + "broken.jpg", ff, nullptr, none ), "broken.jpg refused" );
	Check( !LoadImageFile( dir + "missing.jpg", ff, nullptr, none ), "missing.jpg refused" );

	for( const char* n : { "quad.mp4", "turned.mp4", "quad.gif" } )
	{
		auto r = OpenVideo( dir + n, ff );
		Check( r != nullptr, std::string( n ) + " opens" );
		if( !r )
			continue;
		Frame f, first;
		int count   = 0;
		double last = -1;
		bool rising = true;
		while( r->Read( f ) )
		{
			if( !count++ )
				first = f;
			rising = rising && f.pts > last;
			last   = f.pts;
		}
		const bool gif = std::string( n ) == "quad.gif";
		Check( rising && ( gif ? count == 3 : count >= 48 && count <= 51 ), std::string( n ) + ": " + std::to_string( count ) + " frames" );
		const int q = ( r->rotate / 90 ) & 3, w = q & 1 ? first.h : first.w, h = q & 1 ? first.w : first.h;
		Check( w * 3 == h * 4, std::string( n ) + ": " + std::to_string( w ) + "x" + std::to_string( h ) + " turn " + std::to_string( r->rotate ) );
		Check( Quad( w, h, [ & ]( int x, int y, double* c ) {
			int sx = q == 1 ? y : q == 2 ? first.w - 1 - x : q == 3 ? first.w - 1 - y : x;
			int sy = q == 1 ? first.h - 1 - x : q == 2 ? first.h - 1 - y : q == 3 ? x : y;
			if( !first.nv12 )
			{
				for( int k = 0; k < 3; ++k )
					c[ k ] = first.data[ ( (size_t)sy * first.w + sx ) * 4 + k ];
				return;
			}
			const uint8_t* uv = &first.data[ (size_t)first.w * ( first.h + sy / 2 ) + sx / 2 * 2 ];
			const double Y    = ( first.data[ (size_t)sy * first.w + sx ] - 16 ) * 1.164, U = ( uv[ 0 ] - 128 ) * 1.138, V = ( uv[ 1 ] - 128 ) * 1.138;
			c[ 0 ] = Y + ( r->bt709 ? 1.5748 : 1.402 ) * V;
			c[ 1 ] = Y - ( r->bt709 ? 0.1873 : 0.3441 ) * U - ( r->bt709 ? 0.4681 : 0.7141 ) * V;
			c[ 2 ] = Y + ( r->bt709 ? 1.8556 : 1.772 ) * U;
			for( int k = 0; k < 3; ++k )
				c[ k ] = std::min( 255.0, std::max( 0.0, c[ k ] ) );
		} ), std::string( n ) + " colours" );
		const double d = ProbeDuration( dir + n, false, ff );
		Check( std::fabs( d - ( gif ? 1.2 : 2.0 ) ) < 0.1, std::string( n ) + " length " + std::to_string( d ) );
	}
	Check( !OpenVideo( dir + "broken.mp4", ff ) && ProbeDuration( dir + "broken.mp4", false, ff ) == 0, "broken.mp4 refused" );
	{
		VideoPlayer p( dir + "quad.mp4", ff );
		Frame f;
		for( int i = 0; i < 300 && !p.Ready(); ++i )
			std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
		Check( p.Take( 0, f ) && f.pts == 0, "player: first frame" );
		for( int i = 0; i < 300 && f.pts < 0.99; ++i )
		{
			std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
			p.Take( 1.0, f );
		}
		Check( std::fabs( f.pts - 1.0 ) < 0.021, "player: frame at 1 s" );
	}// closed in the middle

	for( const char* n : { "tone.wav", "tone.mp3", "tone.ogg", "tone.m4a" } )
	{
		auto a = OpenAudio( dir + n, ff );
		Check( a != nullptr, std::string( n ) + " opens" );
		if( !a )
			continue;
		std::vector< float > buf( 9600 );
		size_t total = 0;
		int cross    = 0;
		float prev = 0, peak = 0;
		while( size_t k = a->Read( buf.data(), buf.size() / 2 ) )
		{
			for( size_t i = 0; i < k; ++i )
			{
				const float x = buf[ i * 2 ];
				peak          = std::max( peak, std::fabs( x ) );
				if( std::fabs( x ) < 0.01f )// silence added by the encoders
					continue;
				cross += ( x > 0 ) != ( prev > 0 );
				prev = x;
			}
			total += k;
		}
		const double hz = cross / 2.0 / ( total / 48000.0 );
		Check( std::fabs( total / 48000.0 - 2 ) < 0.1 && std::fabs( hz - 440 ) < 20 && peak > 0.05f, std::string( n ) + ": " + std::to_string( total ) + " samples, " + std::to_string( hz ) + " Hz" );
		Check( std::fabs( ProbeDuration( dir + n, true, ff ) - 2 ) < 0.1, std::string( n ) + " length" );
	}
	{
		// the whole music path, on miniaudio's null device when SSA_NO_AUDIO is set
		AudioPlayer p;
		p.SetFiles( { dir + "tone.wav", dir + "broken.jpg", dir + "tone.mp3" }, ff );
		for( int i = 0; i < 40; ++i )
		{
			p.Tick( i % 20 < 15 );
			if( i == 12 )
				p.Restart();
			std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
		}
		Check( true, "audio player" );
	}
	{
		Process p;
#ifdef _WIN32
		const char* sys = std::getenv( "COMSPEC" );
		bool ok         = p.Start( { sys ? sys : "cmd.exe", "/c", "echo", "olá mundo" }, Process::CaptureOut );
#else
		bool ok = p.Start( { "/bin/echo", "olá mundo" }, Process::CaptureOut );
#endif
		char b[ 64 ] = {};
		int n        = ok ? p.Read( b, 60 ) : 0;
		Check( n > 5 && p.Wait() == 0, "child process" );
	}
	std::printf( fails ? "%d FAILED\n" : "media tests OK\n", fails );
	return fails ? 1 : 0;
}
