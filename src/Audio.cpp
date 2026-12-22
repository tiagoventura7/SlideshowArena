#include "Audio.h"
#include "Media.h"
#include "Platform.h"
#include <miniaudio/miniaudio.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>

namespace ssa
{
static double Clock()
{
	using namespace std::chrono;
	return duration< double >( steady_clock::now().time_since_epoch() ).count();
}

static bool InitContext( ma_context& c )
{
	if( std::getenv( "SSA_NO_AUDIO" ) )// tests: no sound card
	{
		ma_backend null = ma_backend_null;
		return ma_context_init( &null, 1, nullptr, &c ) == MA_SUCCESS;
	}
	return ma_context_init( nullptr, 0, nullptr, &c ) == MA_SUCCESS;
}

struct AudioPlayer::Impl
{
	ma_context ctx{};
	ma_device dev{};
	ma_pcm_rb rb{};
	bool ctxOk = false, devOk = false;
	std::atomic< bool > flush{ false };
	float gain = 0;// audio thread only

	static void Callback( ma_device* dev, void* out, const void*, ma_uint32 frames )
	{
		( (AudioPlayer*)dev->pUserData )->Fill( (float*)out, frames );
	}
};

AudioPlayer::AudioPlayer() : d( new Impl ) {}

AudioPlayer::~AudioPlayer()
{
	stop = true;
	if( th.joinable() )
		th.join();
}

void AudioPlayer::SetFiles( const std::vector< std::string >& f, const std::string& ff )
{
	std::lock_guard< std::mutex > l( m );
	if( f == files && ff == ffmpeg )
		return;
	files  = f;
	ffmpeg = ff;
	++filesRev;
	if( !files.empty() && !th.joinable() )// slideshows without music never touch the sound card
		th = std::thread( [ this ]() { Run(); } );
}

void AudioPlayer::SetDevice( const std::string& name )
{
	std::lock_guard< std::mutex > l( m );
	if( name == device )
		return;
	device = name;
	++deviceRev;
}

void AudioPlayer::Tick( bool play )
{
	wantPlay = play;
	lastTick = Clock();
}

// audio thread
void AudioPlayer::Fill( float* out, unsigned frames )
{
	const bool on      = wantPlay && !d->flush && Clock() - lastTick < 0.4;
	const float target = on ? 1.0f : 0.0f;
	const float step   = 1.0f / ( 48000 * 0.03f );// 30 ms fades: no clicks
	const float vol    = volume;
	if( !on && d->gain <= 0 )
	{
		if( d->flush )
		{
			ma_pcm_rb_seek_read( &d->rb, ma_pcm_rb_available_read( &d->rb ) );
			d->flush = false;
		}
		return;// miniaudio hands over a silent buffer
	}
	unsigned done = 0;
	while( done < frames )
	{
		ma_uint32 n = frames - done;
		void* p     = nullptr;
		if( ma_pcm_rb_acquire_read( &d->rb, &n, &p ) != MA_SUCCESS || n == 0 )
			break;
		const float* in = (const float*)p;
		for( ma_uint32 i = 0; i < n; ++i )
		{
			d->gain += std::max( -step, std::min( step, target - d->gain ) );
			out[ ( done + i ) * 2 ]     = in[ i * 2 ] * d->gain * vol;
			out[ ( done + i ) * 2 + 1 ] = in[ i * 2 + 1 ] * d->gain * vol;
		}
		ma_pcm_rb_commit_read( &d->rb, n );
		done += n;
	}
	if( done < frames && !on )
		d->gain = 0;// nothing left to fade
}

void AudioPlayer::Run()
{
	MediaThread com;
	d->ctxOk = InitContext( d->ctx );
	if( !d->ctxOk || ma_pcm_rb_init( ma_format_f32, 2, 48000, nullptr, nullptr, &d->rb ) != MA_SUCCESS )
	{
		Log( "no audio system" );
		if( d->ctxOk )
			ma_context_uninit( &d->ctx );
		return;
	}
	unsigned seenFiles = filesRev - 1, seenDevice = deviceRev - 1, seenRestart = restarts;
	std::vector< std::string > list;
	std::string ff;
	size_t idx = 0, failedInARow = 0;
	std::unique_ptr< AudioReader > reader;
	std::vector< float > buf( 4800 * 2 );
	double retryDevice = 0;

	auto closeDevice = [ & ]() {
		if( d->devOk )
			ma_device_uninit( &d->dev );
		d->devOk = false;
		d->gain  = 0;
	};
	while( !stop )
	{
		if( seenDevice != deviceRev )
		{
			seenDevice = deviceRev;
			closeDevice();
			retryDevice = 0;
		}
		if( d->devOk && ma_device_get_state( &d->dev ) == ma_device_state_stopped )// unplugged
			closeDevice();
		if( seenFiles != filesRev || seenRestart != restarts )
		{
			seenRestart = restarts;
			{
				std::lock_guard< std::mutex > l( m );
				seenFiles = filesRev;
				list      = files;
				ff        = ffmpeg;
			}
			reader.reset();
			idx = failedInARow = 0;
			if( d->devOk )
			{
				d->flush = true;
				for( int i = 0; d->flush && !stop && i < 200; ++i )
					std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
			}
			if( d->flush || !d->devOk )
			{
				closeDevice();
				d->flush = false;
				ma_pcm_rb_reset( &d->rb );
			}
		}
		if( !d->devOk && wantPlay && !list.empty() && Clock() > retryDevice )
		{
			std::string name;
			{
				std::lock_guard< std::mutex > l( m );
				name = device;
			}
			ma_device_config c     = ma_device_config_init( ma_device_type_playback );
			c.playback.format      = ma_format_f32;
			c.playback.channels    = 2;
			c.sampleRate           = 48000;
			c.dataCallback         = Impl::Callback;
			c.pUserData            = this;
			ma_device_info* infos  = nullptr;
			ma_uint32 n            = 0;
			ma_device_id id;
			if( !name.empty() && ma_context_get_devices( &d->ctx, &infos, &n, nullptr, nullptr ) == MA_SUCCESS )
				for( ma_uint32 i = 0; i < n; ++i )
					if( name == infos[ i ].name )
						id = infos[ i ].id, c.playback.pDeviceID = &id;
			if( !name.empty() && !c.playback.pDeviceID )
				Log( "audio device \"%s\" not found, using the default one", name.c_str() );
			d->devOk = ma_device_init( &d->ctx, &c, &d->dev ) == MA_SUCCESS;
			if( d->devOk && ma_device_start( &d->dev ) != MA_SUCCESS )
				closeDevice();
			Log( d->devOk ? "audio device: %s" : "could not open the audio device (%s)", d->devOk ? d->dev.playback.name : name.c_str() );
			retryDevice = Clock() + 3;
		}

		// keep about half a second decoded
		bool idle = true;
		if( !list.empty() && failedInARow < list.size() && ma_pcm_rb_available_read( &d->rb ) < 24000 )
		{
			if( !reader )
			{
				if( idx >= list.size() && loop )
					idx = 0;
				if( idx < list.size() )
				{
					reader = OpenAudio( list[ idx ], ff );
					if( !reader )
						Log( "cannot play %s", list[ idx ].c_str() ), ++failedInARow, ++idx;
				}
			}
			if( reader )
			{
				size_t n = reader->Read( buf.data(), buf.size() / 2 );
				if( n > 0 )
					failedInARow = 0;
				else
				{
					reader.reset();
					++idx;
				}
				size_t off = 0;
				while( off < n )
				{
					ma_uint32 k = (ma_uint32)( n - off );
					void* p     = nullptr;
					if( ma_pcm_rb_acquire_write( &d->rb, &k, &p ) != MA_SUCCESS || k == 0 )
						break;
					std::memcpy( p, &buf[ off * 2 ], k * 8 );
					ma_pcm_rb_commit_write( &d->rb, k );
					off += k;
				}
				idle = n == 0;
			}
		}
		if( idle )
			std::this_thread::sleep_for( std::chrono::milliseconds( 15 ) );
	}
	closeDevice();
	ma_pcm_rb_uninit( &d->rb );
	ma_context_uninit( &d->ctx );
}

std::vector< std::string > AudioPlayer::Devices()
{
	std::vector< std::string > out;
	ma_context c;
	if( !InitContext( c ) )
		return out;
	ma_device_info* infos = nullptr;
	ma_uint32 n           = 0;
	if( ma_context_get_devices( &c, &infos, &n, nullptr, nullptr ) == MA_SUCCESS )
		for( ma_uint32 i = 0; i < n; ++i )
			out.push_back( infos[ i ].name );
	ma_context_uninit( &c );
	return out;
}

}// namespace ssa
