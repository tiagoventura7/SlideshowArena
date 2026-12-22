// macOS: AVFoundation (video), ExtAudioFile (audio) and ImageIO (pictures).
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreServices/CoreServices.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <ImageIO/ImageIO.h>
#include "Media.h"
#include "Platform.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ssa
{
namespace
{
NSURL* Url( const std::string& path )
{
	NSString* s = [[NSFileManager defaultManager] stringWithFileSystemRepresentation:path.c_str() length:path.size()];
	return s ? [NSURL fileURLWithPath:s] : nil;
}

class AvVideo : public VideoReader
{
public:
	~AvVideo() override
	{
		@autoreleasepool
		{
			[reader cancelReading];
			output = nil;
			reader = nil;
			asset  = nil;
		}
	}
	bool Open( const std::string& path )
	{
		@autoreleasepool
		{
			NSURL* url = Url( path );
			if( !url )
				return false;
			asset = [AVURLAsset URLAssetWithURL:url options:nil];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
			AVAssetTrack* track = [[asset tracksWithMediaType:AVMediaTypeVideo] firstObject];
#pragma clang diagnostic pop
			if( !track )
				return false;
			NSError* err = nil;
			reader       = [AVAssetReader assetReaderWithAsset:asset error:&err];
			if( !reader )
				return false;
			NSDictionary* settings = @{ (id)kCVPixelBufferPixelFormatTypeKey : @( kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ) };
			output = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:track outputSettings:settings];
			output.alwaysCopiesSampleData = NO;
			if( ![reader canAddOutput:output] )
				return false;
			[reader addOutput:output];
			if( ![reader startReading] )
				return false;
			const CGAffineTransform t = track.preferredTransform;
			rotate   = ( (int)std::lround( std::atan2( t.b, t.a ) * 180.0 / M_PI / 90.0 ) * 90 + 360 ) % 360;
			duration = CMTimeGetSeconds( track.timeRange.duration );
			if( !std::isfinite( duration ) )
				duration = 0;
			return true;
		}
	}
	bool Read( Frame& f ) override
	{
		@autoreleasepool
		{
			for( ;; )
			{
				CMSampleBufferRef s = [output copyNextSampleBuffer];
				if( !s )
					return false;
				CVPixelBufferRef b = CMSampleBufferGetImageBuffer( s );
				if( !b )
				{
					CFRelease( s );
					continue;
				}
				CopyFrame( b, f );
				f.pts = CMTimeGetSeconds( CMSampleBufferGetPresentationTimeStamp( s ) );
				CFRelease( s );
				return !f.data.empty();
			}
		}
	}
	double duration = 0;

private:
	void CopyFrame( CVPixelBufferRef b, Frame& f )
	{
		if( CVPixelBufferLockBaseAddress( b, kCVPixelBufferLock_ReadOnly ) != kCVReturnSuccess )
		{
			f.data.clear();
			return;
		}
		const int w = (int)CVPixelBufferGetWidth( b ) & ~1, h = (int)CVPixelBufferGetHeight( b ) & ~1;
		f.w = w, f.h = h, f.nv12 = true;
		f.data.resize( (size_t)w * h * 3 / 2 );
		const uint8_t* y  = (const uint8_t*)CVPixelBufferGetBaseAddressOfPlane( b, 0 );
		const uint8_t* uv = (const uint8_t*)CVPixelBufferGetBaseAddressOfPlane( b, 1 );
		const size_t sy = CVPixelBufferGetBytesPerRowOfPlane( b, 0 ), su = CVPixelBufferGetBytesPerRowOfPlane( b, 1 );
		for( int i = 0; i < h; ++i )
			std::memcpy( &f.data[ (size_t)i * w ], y + sy * i, (size_t)w );
		for( int i = 0; i < h / 2; ++i )
			std::memcpy( &f.data[ (size_t)( h + i ) * w ], uv + su * i, (size_t)w );
		if( first )
		{
			first = false;
			bt709 = h >= 720 || w >= 1280;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
			CFTypeRef m = CVBufferGetAttachment( b, kCVImageBufferYCbCrMatrixKey, nullptr );
			if( m && CFGetTypeID( m ) == CFStringGetTypeID() )
				bt709 = !CFEqual( m, kCVImageBufferYCbCrMatrix_ITU_R_601_4 );
			CFTypeRef a = CVBufferGetAttachment( b, kCVImageBufferPixelAspectRatioKey, nullptr );
#pragma clang diagnostic pop
			if( a && CFGetTypeID( a ) == CFDictionaryGetTypeID() )
			{
				NSDictionary* d = (__bridge NSDictionary*)a;
				double hs       = [d[ (id)kCVImageBufferPixelAspectRatioHorizontalSpacingKey ] doubleValue];
				double vs       = [d[ (id)kCVImageBufferPixelAspectRatioVerticalSpacingKey ] doubleValue];
				if( hs > 0 && vs > 0 )
					sar = hs / vs;
			}
		}
		CVPixelBufferUnlockBaseAddress( b, kCVPixelBufferLock_ReadOnly );
	}
	AVURLAsset* asset                = nil;
	AVAssetReader* reader            = nil;
	AVAssetReaderTrackOutput* output = nil;
	bool first                       = true;
};

class ExtAudio : public AudioReader
{
public:
	~ExtAudio() override
	{
		if( file )
			ExtAudioFileDispose( file );
	}
	bool Open( const std::string& path )
	{
		@autoreleasepool
		{
			NSURL* url = Url( path );
			if( !url || ExtAudioFileOpenURL( (__bridge CFURLRef)url, &file ) != noErr )
			{
				file = nullptr;
				return false;
			}
		}
		AudioStreamBasicDescription in{}, out{};
		UInt32 size = sizeof( in );
		if( ExtAudioFileGetProperty( file, kExtAudioFileProperty_FileDataFormat, &size, &in ) != noErr || in.mSampleRate <= 0 )
			return false;
		SInt64 frames = 0;
		size          = sizeof( frames );
		if( ExtAudioFileGetProperty( file, kExtAudioFileProperty_FileLengthFrames, &size, &frames ) == noErr )
			duration = (double)frames / in.mSampleRate;
		out.mSampleRate       = 48000;
		out.mFormatID         = kAudioFormatLinearPCM;
		out.mFormatFlags      = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
		out.mChannelsPerFrame = 2;
		out.mBitsPerChannel   = 32;
		out.mBytesPerFrame = out.mBytesPerPacket = 8;
		out.mFramesPerPacket                     = 1;
		return ExtAudioFileSetProperty( file, kExtAudioFileProperty_ClientDataFormat, sizeof( out ), &out ) == noErr;
	}
	size_t Read( float* p, size_t frames ) override
	{
		size_t got = 0;
		while( got < frames )
		{
			AudioBufferList l;
			l.mNumberBuffers                = 1;
			l.mBuffers[ 0 ].mNumberChannels = 2;
			l.mBuffers[ 0 ].mDataByteSize   = (UInt32)( ( frames - got ) * 8 );
			l.mBuffers[ 0 ].mData           = p + got * 2;
			UInt32 n                        = (UInt32)( frames - got );
			if( ExtAudioFileRead( file, &n, &l ) != noErr || n == 0 )
				break;
			got += n;
		}
		return got;
	}
	double Duration() override { return duration; }

private:
	ExtAudioFileRef file = nullptr;
	double duration      = 0;
};
}// namespace

int MacOpenUrl( const std::string& url )
{
	@autoreleasepool
	{
		NSString* s = [NSString stringWithUTF8String:url.c_str()];
		NSURL* u    = s ? [NSURL URLWithString:s] : nil;
		return u ? (int)LSOpenCFURLRef( (__bridge CFURLRef)u, nullptr ) : -1;
	}
}

MediaThread::MediaThread() {}
MediaThread::~MediaThread() {}

std::unique_ptr< VideoReader > NativeVideo( const std::string& path )
{
	std::unique_ptr< AvVideo > v( new AvVideo );
	if( !v->Open( path ) )
		return nullptr;
	return v;
}
std::unique_ptr< AudioReader > NativeAudio( const std::string& path )
{
	std::unique_ptr< ExtAudio > v( new ExtAudio );
	if( !v->Open( path ) )
		return nullptr;
	return v;
}
double NativeDuration( const std::string& path, bool audio )
{
	if( audio )
	{
		ExtAudio a;
		return a.Open( path ) ? a.Duration() : 0;
	}
	AvVideo v;
	return v.Open( path ) ? v.duration : 0;
}

bool NativeImage( const std::string& path, int& w, int& h, std::vector< uint8_t >& px )
{
	@autoreleasepool
	{
		NSURL* url = Url( path );
		if( !url )
			return false;
		CGImageSourceRef src = CGImageSourceCreateWithURL( (__bridge CFURLRef)url, nullptr );
		if( !src )
			return false;
		// a "thumbnail" as big as the picture comes with the EXIF orientation applied
		NSDictionary* o = @{
			(id)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
			(id)kCGImageSourceCreateThumbnailWithTransform : @YES,
			(id)kCGImageSourceThumbnailMaxPixelSize : @16384
		};
		CGImageRef im = CGImageSourceCreateThumbnailAtIndex( src, 0, (__bridge CFDictionaryRef)o );
		CFRelease( src );
		if( !im )
			return false;
		w = (int)CGImageGetWidth( im ), h = (int)CGImageGetHeight( im );
		px.assign( (size_t)w * h * 4, 0 );
		CGColorSpaceRef cs = CGColorSpaceCreateWithName( kCGColorSpaceSRGB );
		CGContextRef c     = CGBitmapContextCreate( px.data(), (size_t)w, (size_t)h, 8, (size_t)w * 4, cs,
		                                            (uint32_t)kCGImageAlphaPremultipliedLast | (uint32_t)kCGBitmapByteOrder32Big );
		CGColorSpaceRelease( cs );
		if( c )
		{
			CGContextDrawImage( c, CGRectMake( 0, 0, w, h ), im );
			CGContextRelease( c );
			for( size_t i = 0; i < px.size(); i += 4 )// back to straight alpha
			{
				const unsigned a = px[ i + 3 ];
				if( a && a < 255 )
					for( int k = 0; k < 3; ++k )
						px[ i + k ] = (uint8_t)std::min( 255u, ( px[ i + k ] * 255u + a / 2 ) / a );
			}
		}
		CGImageRelease( im );
		return c != nullptr;
	}
}

}// namespace ssa
