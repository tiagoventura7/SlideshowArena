#include "Media.h"
#include "Platform.h"
#include "ChildProcess.h"
#include "Show.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <miniaudio/miniaudio.h>
#include <stb_image.h>
#include <webp/decode.h>

namespace ssa
{
// ---------------------------------------------------------------------------
// Pictures
// ---------------------------------------------------------------------------

// EXIF orientation of a JPEG (1..8)
static int ExifOrientation( const std::vector< unsigned char >& b )
{
	if( b.size() < 4 || b[ 0 ] != 0xFF || b[ 1 ] != 0xD8 )
		return 1;
	size_t p = 2;
	while( p + 4 <= b.size() && b[ p ] == 0xFF )
	{
		const int marker = b[ p + 1 ];
		if( marker == 0xFF )
		{
			++p;
			continue;
		}
		if( marker == 0xDA || marker == 0xD9 )
			break;
		const size_t len = ( b[ p + 2 ] << 8 ) | b[ p + 3 ];
		const size_t s = p + 4, end = std::min( b.size(), p + 2 + len );
		if( marker == 0xE1 && s + 14 <= end && !std::memcmp( &b[ s ], "Exif\0\0", 6 ) )
		{
			const size_t t  = s + 6;
			const bool le   = b[ t ] == 'I';
			auto u16        = [ & ]( size_t o ) { return le ? b[ o ] | ( b[ o + 1 ] << 8 ) : ( b[ o ] << 8 ) | b[ o + 1 ]; };
			auto u32        = [ & ]( size_t o ) { return le ? (size_t)u16( o ) | ( (size_t)u16( o + 2 ) << 16 ) : ( (size_t)u16( o ) << 16 ) | (size_t)u16( o + 2 ); };
			const size_t d  = t + u32( t + 4 );
			if( d < t || d + 2 > end )
				return 1;
			const int n = u16( d );
			for( int i = 0; i < n; ++i )
			{
				const size_t e = d + 2 + (size_t)i * 12;
				if( e + 12 > end )
					break;
				if( u16( e ) == 0x0112 )
				{
					int o = u16( e + 8 );
					return o >= 1 && o <= 8 ? o : 1;
				}
			}
			return 1;
		}
		p += 2 + len;
	}
	return 1;
}

static void Orient( int& w, int& h, std::vector< uint8_t >& px, int o )
{
	if( o <= 1 || o > 8 )
		return;
	const bool swap = o >= 5;
	const int W = swap ? h : w, H = swap ? w : h;
	std::vector< uint32_t > dst( (size_t)W * H );
	const uint32_t* src = (const uint32_t*)px.data();
	for( int y = 0; y < H; ++y )
		for( int x = 0; x < W; ++x )
		{
			int sx = x, sy = y;
			switch( o )
			{
				case 2: sx = w - 1 - x; break;
				case 3: sx = w - 1 - x, sy = h - 1 - y; break;
				case 4: sy = h - 1 - y; break;
				case 5: sx = y, sy = x; break;
				case 6: sx = y, sy = h - 1 - x; break;
				case 7: sx = w - 1 - y, sy = h - 1 - x; break;
				case 8: sx = w - 1 - y, sy = x; break;
			}
			dst[ (size_t)y * W + x ] = src[ (size_t)sy * w + sx ];
		}
	std::memcpy( px.data(), dst.data(), px.size() );
	w = W, h = H;
}

static bool FfmpegImage( const std::string& path, const std::string& ffmpeg, int& w, int& h, std::vector< uint8_t >& px )
{
	if( ffmpeg.empty() )
		return false;
	Process p;
	if( !p.Start( { ffmpeg, "-v", "error", "-nostdin", "-i", path, "-frames:v", "1", "-pix_fmt", "rgba", "-c:v", "png", "-f", "image2pipe", "-" }, Process::CaptureOut ) )
		return false;
	std::vector< uint8_t > png;
	std::vector< uint8_t > buf( 1 << 18 );
	for( int n; ( n = p.Read( buf.data(), (int)buf.size() ) ) > 0; )
		png.insert( png.end(), buf.begin(), buf.begin() + n );
	p.Wait();
	int c           = 0;
	stbi_uc* pixels = png.empty() ? nullptr : stbi_load_from_memory( png.data(), (int)png.size(), &w, &h, &c, 4 );
	if( !pixels )
		return false;
	px.assign( pixels, pixels + (size_t)w * h * 4 );
	stbi_image_free( pixels );
	return true;
}

void Reduce( Image& im, int w, int h )
{
	w = std::min( im.w, std::max( 1, w ) ), h = std::min( im.h, std::max( 1, h ) );
	if( w == im.w && h == im.h )
		return;
	std::vector< uint8_t > out( (size_t)w * h * 4 );
	std::vector< float > row( (size_t)w * 4 ), acc( (size_t)w * 4 );
	const double sx = (double)im.w / w, sy = (double)im.h / h;
	struct Span
	{
		int a, b;
		float wa, wb;
	};
	auto spans = []( int n, int size, double s ) {
		std::vector< Span > v( (size_t)n );
		for( int i = 0; i < n; ++i )
		{
			double x0 = i * s, x1 = std::min( (double)size, ( i + 1 ) * s );
			int a = std::min( size - 1, (int)x0 ), b = std::min( size - 1, (int)std::ceil( x1 ) - 1 );
			v[ i ] = { a, std::max( a, b ), (float)( std::min( x1, a + 1.0 ) - x0 ), (float)( x1 - std::max( a, b ) ) };
		}
		return v;
	};
	auto cols = spans( w, im.w, sx ), rows = spans( h, im.h, sy );
	auto rowAvg = [ & ]( int y ) {
		const uint8_t* p = &im.px[ (size_t)y * im.w * 4 ];
		for( int x = 0; x < w; ++x )
		{
			const Span& s = cols[ x ];
			float r[ 4 ];
			const uint8_t* q = p + (size_t)s.a * 4;
			for( int k = 0; k < 4; ++k )
				r[ k ] = q[ k ] * s.wa;
			if( s.b > s.a )
			{
				int m[ 4 ] = {};
				for( int i = s.a + 1; i < s.b; ++i )
				{
					q += 4;
					m[ 0 ] += q[ 0 ], m[ 1 ] += q[ 1 ], m[ 2 ] += q[ 2 ], m[ 3 ] += q[ 3 ];
				}
				q = p + (size_t)s.b * 4;
				for( int k = 0; k < 4; ++k )
					r[ k ] += m[ k ] + q[ k ] * s.wb;
			}
			std::memcpy( &row[ (size_t)x * 4 ], r, sizeof( r ) );
		}
	};
	int held         = -1;
	const float norm = (float)( 1.0 / ( sx * sy ) );
	for( int y = 0; y < h; ++y )
	{
		std::fill( acc.begin(), acc.end(), 0.0f );
		const Span& s = rows[ y ];
		for( int i = s.a; i <= s.b; ++i )
		{
			if( held != i )
				rowAvg( held = i );
			const float k = i == s.a ? s.wa : i == s.b ? s.wb : 1.0f;
			for( size_t j = 0; j < acc.size(); ++j )
				acc[ j ] += row[ j ] * k;
		}
		uint8_t* o = &out[ (size_t)y * w * 4 ];
		for( size_t j = 0; j < acc.size(); ++j )
			o[ j ] = (uint8_t)std::min( 255.0f, acc[ j ] * norm + 0.5f );
	}
	im.px.swap( out );
	im.w = w, im.h = h;
}

bool LoadImageFile( const std::string& path, const std::string& ffmpeg, const std::function< double( int, int ) >& scale, Image& im )
{
	int w = 0, h = 0, c = 0;
	std::vector< uint8_t > px;
	bool ok = false, opaque = false;
	{
		std::vector< unsigned char > file;
		if( !ReadFile( path, file ) )
			return false;
		if( file.size() > 12 && !std::memcmp( &file[ 0 ], "RIFF", 4 ) && !std::memcmp( &file[ 8 ], "WEBP", 4 ) )
		{
			if( uint8_t* p = WebPDecodeRGBA( file.data(), file.size(), &w, &h ) )
			{
				px.assign( p, p + (size_t)w * h * 4 );
				WebPFree( p );
				ok = true;
			}
		}
		else if( stbi_uc* p = stbi_load_from_memory( file.data(), (int)file.size(), &w, &h, &c, 4 ) )
		{
			px.assign( p, p + (size_t)w * h * 4 );
			stbi_image_free( p );
			ok     = true;
			opaque = c == 1 || c == 3;
			Orient( w, h, px, ExifOrientation( file ) );
		}
	}
	if( !ok )
		ok = NativeImage( path, w, h, px );
	if( !ok )
		ok = FfmpegImage( path, ffmpeg, w, h, px );
	if( !ok || w < 1 || h < 1 )
		return false;
	if( !opaque )
		for( size_t i = 0; i < px.size(); i += 4 )
		{
			const unsigned a = px[ i + 3 ];
			if( a == 255 )
				continue;
			for( int k = 0; k < 3; ++k )
				px[ i + k ] = (uint8_t)( ( px[ i + k ] * a + 127 ) / 255 );
		}
	im.w = im.origW = w;
	im.h = im.origH = h;
	im.px.swap( px );
	double s = std::min( { 1.0, scale ? scale( w, h ) : 1.0, 16384.0 / std::max( w, h ) } );
	if( s < 1 )
		Reduce( im, (int)std::ceil( w * s ), (int)std::ceil( h * s ) );
	return true;
}

// ---------------------------------------------------------------------------
// Animated GIF
// ---------------------------------------------------------------------------

namespace
{
class GifReader : public VideoReader
{
public:
	static std::unique_ptr< GifReader > Open( const std::string& path )
	{
		std::vector< unsigned char > f;
		if( !ReadFile( path, f ) || f.size() < 14 || std::memcmp( &f[ 0 ], "GIF8", 4 ) )
			return nullptr;
		size_t frames = 1;
		for( size_t i = 13; i + 2 < f.size(); ++i )
			if( f[ i ] == 0x21 && f[ i + 1 ] == 0xF9 && f[ i + 2 ] == 4 )
				++frames;
		const size_t bytes = (size_t)( f[ 6 ] | f[ 7 ] << 8 ) * (size_t)( f[ 8 ] | f[ 9 ] << 8 ) * 4 * frames;
		if( bytes > (size_t)700 << 20 )
		{
			Log( "%s: GIF too big (%d MB decoded); convert it to MP4", path.c_str(), (int)( bytes >> 20 ) );
			return nullptr;
		}
		std::unique_ptr< GifReader > r( new GifReader );
		int c = 0;
		r->px = stbi_load_gif_from_memory( f.data(), (int)f.size(), &r->delays, &r->w, &r->h, &r->n, &c, 4 );
		return r->px ? std::move( r ) : nullptr;
	}
	~GifReader() override
	{
		stbi_image_free( px );
		stbi_image_free( delays );
	}
	double Delay( int k ) const { return delays && delays[ k ] >= 20 ? delays[ k ] / 1000.0 : 0.1; }
	double Duration() const
	{
		double d = 0;
		for( int k = 0; k < n; ++k )
			d += Delay( k );
		return d;
	}
	bool Read( Frame& f ) override
	{
		if( i >= n )
			return false;
		f.w = w, f.h = h, f.nv12 = false, f.pts = t;
		const size_t size = (size_t)w * h * 4;
		f.data.assign( px + size * i, px + size * ( i + 1 ) );
		for( size_t k = 0; k < size; k += 4 )
			if( f.data[ k + 3 ] == 0 )
				f.data[ k ] = f.data[ k + 1 ] = f.data[ k + 2 ] = 0;
		t += Delay( i++ );
		return true;
	}

private:
	stbi_uc* px = nullptr;
	int* delays = nullptr;
	int w = 0, h = 0, n = 0, i = 0;
	double t = 0;
};

// ---------------------------------------------------------------------------
// ffmpeg (only when the system cannot read the file and ffmpeg is installed)
// ---------------------------------------------------------------------------

class FfmpegVideo : public VideoReader
{
public:
	bool Open( const std::string& path, const std::string& ffmpeg )
	{
		if( !p.Start( { ffmpeg, "-v", "error", "-nostdin", "-i", path, "-an", "-sn", "-dn", "-vf",
		                "scale=w=trunc(iw*sar/2)*2:h=trunc(ih/2)*2,setsar=1", "-pix_fmt", "yuv420p", "-f", "yuv4mpegpipe", "-" },
		              Process::CaptureOut ) )
			return false;
		std::string head = Line();
		if( head.rfind( "YUV4MPEG2", 0 ) != 0 )
			return false;
		for( size_t a = 0; a < head.size(); )
		{
			size_t b = std::min( head.size(), head.find( ' ', a ) );
			if( head[ a ] == 'W' )
				w = std::atoi( &head[ a + 1 ] );
			else if( head[ a ] == 'H' )
				h = std::atoi( &head[ a + 1 ] );
			else if( head[ a ] == 'F' )
			{
				double x = 25, y = 1;
				if( std::sscanf( &head[ a + 1 ], "%lf:%lf", &x, &y ) == 2 && x > 0 && y > 0 )
					fps = x / y;
			}
			a = b + 1;
		}
		bt709 = h >= 720 || w >= 1280;
		return w > 0 && h > 0;
	}
	bool Read( Frame& f ) override
	{
		if( Line().rfind( "FRAME", 0 ) != 0 )
			return false;
		const size_t y = (size_t)w * h, c = y / 4;
		uv.resize( c * 2 );
		f.w = w, f.h = h, f.nv12 = true;
		f.data.resize( y + c * 2 );
		if( !p.ReadAll( f.data.data(), y ) || !p.ReadAll( uv.data(), c * 2 ) )
			return false;
		uint8_t* o = &f.data[ y ];
		for( size_t i = 0; i < c; ++i )
			o[ i * 2 ] = uv[ i ], o[ i * 2 + 1 ] = uv[ c + i ];
		f.pts = n++ / fps;
		return true;
	}

private:
	std::string Line()
	{
		std::string s;
		char ch;
		while( s.size() < 400 && p.Read( &ch, 1 ) == 1 && ch != '\n' )
			s += ch;
		return s;
	}
	Process p;
	int w = 0, h = 0;
	double fps  = 25;
	long long n = 0;
	std::vector< uint8_t > uv;
};

class FfmpegAudio : public AudioReader
{
public:
	bool Open( const std::string& path, const std::string& ffmpeg )
	{
		return p.Start( { ffmpeg, "-v", "error", "-nostdin", "-i", path, "-vn", "-f", "f32le", "-ar", "48000", "-ac", "2", "-" }, Process::CaptureOut );
	}
	size_t Read( float* out, size_t frames ) override
	{
		size_t got = 0, want = frames * 8;
		while( got < want )
		{
			int n = p.Read( (char*)out + got, (int)( want - got ) );
			if( n <= 0 )
				break;
			got += (size_t)n;
		}
		return got / 8;
	}

private:
	Process p;
};

double FfmpegDuration( const std::string& path, bool audio, const std::string& ffmpeg )
{
	Process p;
	if( !p.Start( { ffmpeg, "-hide_banner", "-nostdin", "-i", path }, Process::CaptureErr ) )
		return 0;
	std::string s;
	char buf[ 4096 ];
	for( int n; ( n = p.Read( buf, sizeof( buf ) ) ) > 0; )
		s.append( buf, (size_t)n );
	p.Wait();
	int hh = 0, mm = 0;
	double ss  = 0;
	size_t pos = s.find( "Duration: " );
	if( s.find( audio ? "Audio:" : "Video:" ) == s.npos || pos == s.npos ||
	    std::sscanf( s.c_str() + pos + 10, "%d:%d:%lf", &hh, &mm, &ss ) != 3 )
		return 0;
	return hh * 3600 + mm * 60 + ss;
}

// ---------------------------------------------------------------------------
// miniaudio: wav, mp3, flac, ogg
// ---------------------------------------------------------------------------

class MaReader : public AudioReader
{
public:
	~MaReader() override
	{
		if( open )
			ma_decoder_uninit( &dec );
	}
	bool Open( const std::string& path )
	{
		ma_decoder_config c = ma_decoder_config_init( ma_format_f32, 2, 48000 );
#ifdef _WIN32
		open = ma_decoder_init_file_w( U8Path( path ).c_str(), &c, &dec ) == MA_SUCCESS;
#else
		open = ma_decoder_init_file( path.c_str(), &c, &dec ) == MA_SUCCESS;
#endif
		return open;
	}
	size_t Read( float* out, size_t frames ) override
	{
		ma_uint64 n = 0;
		ma_decoder_read_pcm_frames( &dec, out, frames, &n );
		return (size_t)n;
	}
	double Duration() override
	{
		ma_uint64 n = 0;
		return ma_decoder_get_length_in_pcm_frames( &dec, &n ) == MA_SUCCESS ? n / 48000.0 : 0;
	}

private:
	ma_decoder dec{};
	bool open = false;
};

bool HasExt( const std::string& p, const char* ext )
{
	const size_t n = std::strlen( ext );
	if( p.size() < n )
		return false;
	for( size_t i = 0; i < n; ++i )
		if( std::tolower( (unsigned char)p[ p.size() - n + i ] ) != ext[ i ] )
			return false;
	return true;
}
}// namespace

std::unique_ptr< VideoReader > OpenVideo( const std::string& path, const std::string& ffmpeg )
{
	if( HasExt( path, ".gif" ) )
	{
		if( auto g = GifReader::Open( path ) )
			return g;
	}
	else if( auto v = NativeVideo( path ) )
		return v;
	if( !ffmpeg.empty() )
	{
		std::unique_ptr< FfmpegVideo > f( new FfmpegVideo );
		if( f->Open( path, ffmpeg ) )
			return f;
	}
	return nullptr;
}

std::unique_ptr< AudioReader > OpenAudio( const std::string& path, const std::string& ffmpeg )
{
	{
		std::unique_ptr< MaReader > r( new MaReader );
		if( r->Open( path ) )
			return r;
	}
	if( auto n = NativeAudio( path ) )
		return n;
	if( !ffmpeg.empty() )
	{
		std::unique_ptr< FfmpegAudio > f( new FfmpegAudio );
		if( f->Open( path, ffmpeg ) )
			return f;
	}
	return nullptr;
}

double ProbeDuration( const std::string& path, bool audio, const std::string& ffmpeg )
{
	if( !audio && HasExt( path, ".gif" ) )
	{
		if( auto g = GifReader::Open( path ) )
			return g->Duration();
	}
	else
	{
		if( audio )
		{
			MaReader r;
			double d = r.Open( path ) ? r.Duration() : 0;
			if( d > 0 )
				return d;
		}
		double d = NativeDuration( path, audio );
		if( d > 0 )
			return d;
	}
	if( !ffmpeg.empty() )
		return FfmpegDuration( path, audio, ffmpeg );
	if( audio )
	{
		// readable, but it does not say how long it is (Ogg on Windows): count
		MaReader r;
		std::vector< float > buf( 48000 * 2 );
		size_t total = 0;
		if( r.Open( path ) )
			while( size_t n = r.Read( buf.data(), 48000 ) )
				total += n;
		return total / 48000.0;
	}
	return 0;
}

// ---------------------------------------------------------------------------

VideoPlayer::VideoPlayer( const std::string& path, const std::string& ffmpeg )
{
	th = std::thread( [ = ]() { Run( path, ffmpeg ); } );
}

VideoPlayer::~VideoPlayer()
{
	{
		std::lock_guard< std::mutex > l( m );
		stop = true;
	}
	cv.notify_all();
	th.join();
}

void VideoPlayer::Run( std::string path, std::string ffmpeg )
{
	MediaThread com;
	auto r = OpenVideo( path, ffmpeg );
	if( !r )
	{
		Log( "cannot play %s", path.c_str() );
		failed = true;
		return;
	}
	double first = 0;
	bool any     = false;
	for( ;; )
	{
		Frame f;
		{
			std::unique_lock< std::mutex > l( m );
			cv.wait( l, [ & ]() { return stop || queue.size() < 6; } );
			if( stop )
				return;
			if( !spare.empty() )
				f = std::move( spare.back() ), spare.pop_back();
		}
		if( !r->Read( f ) )
			break;
		if( !any )
		{
			any       = true;
			first     = f.pts;
			rotate    = r->rotate;
			sar       = r->sar;
			bt709     = r->bt709;
			fullRange = r->fullRange;
		}
		f.pts -= first;
		std::lock_guard< std::mutex > l( m );
		queue.push_back( std::move( f ) );
		ready = true;
	}
	if( !any )
	{
		Log( "no pictures in %s", path.c_str() );
		failed = true;
	}
}

bool VideoPlayer::Take( double t, Frame& out )
{
	bool got = false;
	{
		std::lock_guard< std::mutex > l( m );
		while( !queue.empty() && queue.front().pts <= t + 0.002 )
		{
			if( !out.data.empty() && spare.size() < 3 )
				spare.push_back( std::move( out ) );
			out = std::move( queue.front() );
			queue.pop_front();
			got = true;
		}
	}
	if( got )
		cv.notify_all();
	return got;
}

// ---------------------------------------------------------------------------
// Lengths
// ---------------------------------------------------------------------------

namespace
{
struct Lens
{
	struct Job
	{
		std::string path;
		bool audio;
		std::string ffmpeg;
	};
	std::mutex m, life;
	std::condition_variable cv;
	std::map< std::pair< std::string, bool >, double > known;
	std::deque< Job > jobs;
	bool stop = false;
	int refs  = 0;
	unsigned epoch = 0;
	std::thread th;
	std::atomic< unsigned > version{ 1 };

	void Run()
	{
		MediaThread com;
		for( ;; )
		{
			Job j;
			unsigned ep;
			{
				std::unique_lock< std::mutex > l( m );
				cv.wait( l, [ & ]() { return stop || !jobs.empty(); } );
				if( stop )
					return;
				j = jobs.front();
				jobs.pop_front();
				ep = epoch;
			}
			std::error_code ec;
			double d = std::filesystem::is_regular_file( U8Path( j.path ), ec ) ? ProbeDuration( j.path, j.audio, j.ffmpeg ) : 0;
			if( d <= 0 )
				Log( "cannot read %s", j.path.c_str() );
			std::lock_guard< std::mutex > l( m );
			if( ep == epoch )
				known[ { j.path, j.audio } ] = d > 0.2 ? d : 0;
			++version;
		}
	}
};
Lens& L()
{
	static Lens* l = new Lens;// never destroyed: no thread work during DLL unload
	return *l;
}
}// namespace

void LengthsAcquire()
{
	std::lock_guard< std::mutex > g( L().life );
	if( L().refs++ == 0 )
	{
		L().stop = false;
		L().th   = std::thread( []() { L().Run(); } );
	}
}
void LengthsRelease()
{
	std::lock_guard< std::mutex > g( L().life );
	if( --L().refs == 0 )
	{
		{
			std::lock_guard< std::mutex > l( L().m );
			L().stop = true;
			// what was waiting is asked for again next time
			for( auto& j : L().jobs )
				L().known.erase( { j.path, j.audio } );
			L().jobs.clear();
		}
		L().cv.notify_all();
		L().th.join();
	}
}
double LengthOf( const std::string& path, bool audio, const std::string& ffmpeg )
{
	std::lock_guard< std::mutex > l( L().m );
	auto it = L().known.find( { path, audio } );
	if( it != L().known.end() )
		return it->second;
	L().known[ { path, audio } ] = -1;
	L().jobs.push_back( { path, audio, ffmpeg } );
	L().cv.notify_all();
	return -1;
}
unsigned LengthsVersion()
{
	return L().version;
}
void LengthsForget()
{
	std::lock_guard< std::mutex > l( L().m );
	L().known.clear();
	L().jobs.clear();
	++L().epoch;
	++L().version;
}

}// namespace ssa
