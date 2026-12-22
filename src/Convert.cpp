#include "Convert.h"
#include "Media.h"
#include "Platform.h"
#include "ChildProcess.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <numeric>
#include <random>

namespace fs = std::filesystem;

namespace ssa
{
static std::string F( const char* f, double v )
{
	char b[ 64 ];
	std::snprintf( b, sizeof( b ), f, v );
	for( char* c = b; *c; ++c )// hosts may run with a decimal comma
		if( *c == ',' )
			*c = '.';
	return b;
}

// the steps the plugin's shader does, as ffmpeg filters
static std::string Filters( const Fx& fx, int w, int h )
{
	const std::string W = std::to_string( w ), H = std::to_string( h );
	std::string f = "scale=w=trunc(iw*sar/2)*2:h=ih,setsar=1,";
	if( fx.aspect == ASP_FILL )
		f += "scale=" + W + ":" + H + ":force_original_aspect_ratio=increase:force_divisible_by=2,crop=" + W + ":" + H + ",";
	else if( fx.aspect == ASP_STRETCH )
		f += "scale=" + W + ":" + H + ",";
	else if( fx.aspect == ASP_FIT )
		f += "scale=" + W + ":" + H + ":force_original_aspect_ratio=decrease:force_divisible_by=2,";
	if( fx.size != 100 )
	{
		const std::string k = F( "%.4f", fx.size / 100 );
		f += "scale=w=max(2\\,trunc(iw*" + k + "/2)*2):h=max(2\\,trunc(ih*" + k + "/2)*2),";
	}
	if( fx.flipH )
		f += "hflip,";
	if( fx.flipV )
		f += "vflip,";
	f += "crop=w=min(iw\\," + W + "):h=min(ih\\," + H + "),pad=" + W + ":" + H + ":(ow-iw)/2:(oh-ih)/2:color=black,";
	if( fx.rot != 0 )
		f += "rotate=a=" + F( "%.6f", fx.rot * 0.0628318531 ) + ":c=black,";
	return f;
}

Converter::~Converter()
{
	cancel = true;
	if( th.joinable() )
		th.join();
}

Converter::Status Converter::Get()
{
	std::lock_guard< std::mutex > l( m );
	return st;
}

bool Converter::Start( const Job& job )
{
	{
		std::lock_guard< std::mutex > l( m );
		if( st.state == 1 )
			return false;
		st       = Status();
		st.state = 1;
	}
	if( th.joinable() )
		th.join();
	cancel = false;
	th     = std::thread( [ = ]() { Run( job ); } );
	return true;
}

void Converter::Run( Job job )
{
	MediaThread com;
	auto fail = [ & ]( const std::string& e ) {
		Log( "MP4 export: %s", e.c_str() );
		std::lock_guard< std::mutex > l( m );
		st.state = 3;
		st.error = e;
	};
	const std::string ff = FindFfmpeg( job.show.ffmpeg );
	if( ff.empty() )
		return fail( "ffmpeg" );

	std::error_code ec;
	std::vector< Slide > media;
	std::vector< double > durs;
	for( auto& s : job.show.media )
	{
		if( cancel )
			return fail( "cancel" );
		if( !fs::is_regular_file( U8Path( s.path ), ec ) )
			continue;
		double d = IsImage( s.path ) ? -1 : ProbeDuration( s.path, false, ff );
		if( d < 0 || d > 0.2 )
			media.push_back( s ), durs.push_back( d );
	}
	if( media.empty() )
		return fail( "media" );
	if( job.opt.shuffle )
	{
		std::vector< size_t > o( media.size() );
		std::iota( o.begin(), o.end(), 0 );
		std::shuffle( o.begin(), o.end(), std::mt19937( std::random_device{}() ) );
		auto m2 = media;
		auto d2 = durs;
		for( size_t i = 0; i < o.size(); ++i )
			media[ i ] = m2[ o[ i ] ], durs[ i ] = d2[ o[ i ] ];
	}
	std::vector< std::string > audio;
	job.opt.audioTotal = 0;
	for( auto& a : job.show.audio )
		if( double d = ProbeDuration( a, true, ff ) )
			audio.push_back( a ), job.opt.audioTotal += d;
	const Plan plan = MakePlan( durs, job.opt );

	const fs::path dir = U8Path( DataDir() ) / "Exports";
	fs::create_directories( dir, ec );
	std::string stem;
	for( char c : job.show.name.empty() ? std::string( "slideshow" ) : job.show.name )
		stem += std::string( "\\/:*?\"<>|" ).find( c ) != std::string::npos || (unsigned char)c < 32 ? '_' : c;
	char stamp[ 32 ];
	std::time_t now = std::time( nullptr );
	std::strftime( stamp, sizeof( stamp ), "-%Y%m%d-%H%M%S", std::localtime( &now ) );
	const std::string out = PathToU8( dir / U8Path( stem + stamp + ".mp4" ) ), script = out + ".txt";

	const int w = job.w / 2 * 2, h = job.h / 2 * 2, n = (int)media.size();
	const std::string fps = F( "%.6g", job.show.convFps );
	std::vector< std::string > cmd = { ff, "-y", "-hide_banner", "-loglevel", "error", "-nostats", "-nostdin", "-progress", "pipe:1" };
	std::string g;
	for( int i = 0; i < n; ++i )
	{
		const std::string t = F( "%.3f", plan.clips[ i ] );
		if( durs[ i ] < 0 )
			cmd.insert( cmd.end(), { "-loop", "1", "-framerate", fps } );
		cmd.insert( cmd.end(), { "-t", t, "-i", media[ i ].path } );
		// tpad: a video whose picture is shorter than the file must still reach its transition
		g += "[" + std::to_string( i ) + ":v]" + Filters( media[ i ].fx, w, h ) + "setsar=1,fps=" + fps + ",tpad=stop=-1:stop_mode=clone,trim=duration=" + t +
		     ",format=yuv420p,settb=AVTB,setpts=PTS-STARTPTS[v" + std::to_string( i ) + "];\n";
	}
	std::string last = "v0";
	if( n > 1 && plan.trans > 0 && job.opt.transType != TR_NONE )
	{
		double acc = plan.clips[ 0 ];
		for( int i = 1; i < n; ++i )
		{
			const std::string x = "x" + std::to_string( i );
			g += "[" + last + "][v" + std::to_string( i ) + "]xfade=transition=" + kTransitionKeys[ job.opt.transType ] +
			     ":duration=" + F( "%.3f", plan.trans ) + ":offset=" + F( "%.3f", acc - plan.trans ) + "[" + x + "];\n";
			last = x;
			acc += plan.clips[ i ] - plan.trans;
		}
	}
	else if( n > 1 )
	{
		for( int i = 0; i < n; ++i )
			g += "[v" + std::to_string( i ) + "]";
		g += "concat=n=" + std::to_string( n ) + ":v=1:a=0[vc];\n";
		last = "vc";
	}
	if( !audio.empty() )
	{
		int in = n;
		// several passes over the list instead of -stream_loop: works for any number of files
		int passes = job.loopAudio && job.opt.audioTotal > 0 ? (int)std::ceil( plan.total / job.opt.audioTotal ) : 1;
		passes     = std::max( 1, std::min( passes, 500 ) );
		std::string joined;
		for( size_t a = 0; a < audio.size(); ++a )
		{
			cmd.insert( cmd.end(), { "-i", audio[ a ] } );
			g += "[" + std::to_string( in++ ) + ":a]aresample=48000,aformat=sample_fmts=fltp:channel_layouts=stereo,asplit=" + std::to_string( passes );
			for( int k = 0; k < passes; ++k )
				g += "[a" + std::to_string( a ) + "_" + std::to_string( k ) + "]";
			g += ";\n";
		}
		for( int k = 0; k < passes; ++k )
			for( size_t a = 0; a < audio.size(); ++a )
				joined += "[a" + std::to_string( a ) + "_" + std::to_string( k ) + "]";
		g += joined + "concat=n=" + std::to_string( passes * (int)audio.size() ) + ":v=0:a=1,apad[ac];\n";
	}
	g.resize( g.size() - 2 );
	if( !WriteFileAtomic( script, g ) )
		return fail( "write" );
	cmd.insert( cmd.end(), { "-filter_complex_script", script, "-map", "[" + last + "]" } );
	if( !audio.empty() )
		cmd.insert( cmd.end(), { "-map", "[ac]", "-c:a", "aac", "-b:a", std::to_string( job.show.convAbr ) + "k", "-ar", std::to_string( job.show.convAsr ), "-ac", "2" } );
	cmd.insert( cmd.end(), { "-c:v", "libx264", "-preset", job.show.convPreset, "-pix_fmt", "yuv420p", "-r", fps } );
	if( job.show.convVbr > 0 )
	{
		const std::string v = std::to_string( job.show.convVbr );
		cmd.insert( cmd.end(), { "-b:v", v + "k", "-maxrate", v + "k", "-bufsize", std::to_string( job.show.convVbr * 2 ) + "k" } );
	}
	else
		cmd.insert( cmd.end(), { "-crf", "20" } );
	cmd.insert( cmd.end(), { "-t", F( "%.3f", plan.total ), "-movflags", "+faststart", out } );

	const int kNotStarted = INT_MIN;// (ffmpeg's own exit codes can be negative on Windows)
	auto attempt          = [ & ]( const std::vector< std::string >& c ) {
		Process p;
		if( !p.Start( c, Process::CaptureOut ) )
			return kNotStarted;
		const double t0 = NowSteady();
		std::string acc;
		char buf[ 1024 ];
		for( int k; ( k = p.Read( buf, sizeof( buf ) ) ) > 0; )
		{
			if( cancel )
			{
				p.Kill();
				break;
			}
			acc.append( buf, (size_t)k );
			size_t at = acc.rfind( "out_time_us=" );
			if( at != acc.npos && acc.find( '\n', at ) != acc.npos )
			{
				const double done = std::min( 1.0, std::max( 0.0, std::atof( &acc[ at + 12 ] ) / 1e6 / std::max( 0.1, plan.total ) ) );
				std::lock_guard< std::mutex > l( m );
				st.done = done;
				st.eta  = done > 0.02 ? ( NowSteady() - t0 ) * ( 1 - done ) / done : -1;
				acc.clear();
			}
		}
		return p.Wait();
	};
	int rc = attempt( cmd );
	if( rc != 0 && rc != kNotStarted && !cancel )
	{
		// ffmpeg 8 dropped -filter_complex_script: "-/option file" replaces it
		auto alt = cmd;
		for( auto& a : alt )
			if( a == "-filter_complex_script" )
				a = "-/filter_complex";
		rc = attempt( alt );
	}
	fs::remove( U8Path( script ), ec );
	if( rc != 0 || cancel )
	{
		fs::remove( U8Path( out ), ec );
		return fail( cancel ? "cancel" : rc == kNotStarted ? "long" : "ffmpeg-failed" );
	}
	Log( "MP4 export: %s", out.c_str() );
	std::lock_guard< std::mutex > l( m );
	st.state = 2;
	st.done  = 1;
	st.file  = out;
}

}// namespace ssa
