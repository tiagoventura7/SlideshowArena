// Windows: Media Foundation (video, audio) and WIC (pictures).
#include "Media.h"
#include "Platform.h"
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ssa
{
namespace
{
template< class T >
class Com
{
public:
	Com() = default;
	Com( const Com& )            = delete;
	Com& operator=( const Com& ) = delete;
	~Com() { Reset(); }
	void Reset()
	{
		if( p )
			p->Release();
		p = nullptr;
	}
	T** Out()
	{
		Reset();
		return &p;
	}
	T* operator->() const { return p; }
	operator T*() const { return p; }

private:
	T* p = nullptr;
};

// Loaded at run time: Windows "N" editions come without Media Foundation, and the plugin must still load there.
struct Mf
{
	HRESULT( WINAPI* Startup )( ULONG, DWORD ) = nullptr;
	HRESULT( WINAPI* CreateMediaType )( IMFMediaType** ) = nullptr;
	HRESULT( WINAPI* CreateAttributes )( IMFAttributes**, UINT32 ) = nullptr;
	HRESULT( WINAPI* CreateReader )( LPCWSTR, IMFAttributes*, IMFSourceReader** ) = nullptr;
	bool ok = false;
	Mf()
	{
		HMODULE plat = LoadLibraryExW( L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32 );
		HMODULE rw   = LoadLibraryExW( L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32 );
		if( !plat || !rw )
		{
			Log( "Media Foundation is not installed (Windows N?): videos need the Media Feature Pack or ffmpeg" );
			return;
		}
		auto get = []( HMODULE m, const char* n, auto& f ) { f = (std::decay_t< decltype( f ) >)(void*)GetProcAddress( m, n ); };
		get( plat, "MFStartup", Startup );
		get( plat, "MFCreateMediaType", CreateMediaType );
		get( plat, "MFCreateAttributes", CreateAttributes );
		get( rw, "MFCreateSourceReaderFromURL", CreateReader );
		ok = Startup && CreateMediaType && CreateAttributes && CreateReader && SUCCEEDED( Startup( MF_VERSION, MFSTARTUP_LITE ) );
	}
};
Mf& MF()
{
	static Mf* m = new Mf;
	return *m;
}

bool OpenReader( const std::string& path, Com< IMFSourceReader >& r )
{
	if( !MF().ok )
		return false;
	return SUCCEEDED( MF().CreateReader( U8Path( path ).c_str(), nullptr, r.Out() ) );
}

double ReaderDuration( IMFSourceReader* r )
{
	PROPVARIANT v;
	PropVariantInit( &v );
	double d = 0;
	if( SUCCEEDED( r->GetPresentationAttribute( (DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v ) ) && v.vt == VT_UI8 )
		d = (double)v.uhVal.QuadPart / 1e7;
	PropVariantClear( &v );
	return d;
}

const DWORD kVideo = (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM;
const DWORD kAudio = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;

class MfVideo : public VideoReader
{
public:
	bool Open( const std::string& path )
	{
		if( !OpenReader( path, r ) )
			return false;
		r->SetStreamSelection( (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE );
		if( FAILED( r->SetStreamSelection( kVideo, TRUE ) ) )
			return false;
		Com< IMFMediaType > native;
		if( SUCCEEDED( r->GetNativeMediaType( kVideo, 0, native.Out() ) ) )
		{
			UINT32 v = 0;
			if( SUCCEEDED( native->GetUINT32( MF_MT_VIDEO_ROTATION, &v ) ) )
				rotate = (int)v;// stored counter-clockwise: turning it clockwise by the same angle shows it upright
		}
		Com< IMFMediaType > t;
		if( FAILED( MF().CreateMediaType( t.Out() ) ) )
			return false;
		t->SetGUID( MF_MT_MAJOR_TYPE, MFMediaType_Video );
		t->SetGUID( MF_MT_SUBTYPE, MFVideoFormat_NV12 );
		if( FAILED( r->SetCurrentMediaType( kVideo, nullptr, t ) ) )
		{
			// some decoders only give RGB or YUY2: let the reader convert
			Com< IMFAttributes > a;
			MF().CreateAttributes( a.Out(), 1 );
			a->SetUINT32( MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE );
			if( FAILED( MF().CreateReader( U8Path( path ).c_str(), a, r.Out() ) ) )
				return false;
			r->SetStreamSelection( (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE );
			r->SetStreamSelection( kVideo, TRUE );
			t->SetGUID( MF_MT_SUBTYPE, MFVideoFormat_RGB32 );
			if( FAILED( r->SetCurrentMediaType( kVideo, nullptr, t ) ) )
				return false;
			rgb = true;
		}
		return Format();
	}
	bool Read( Frame& f ) override
	{
		for( ;; )
		{
			DWORD flags = 0;
			LONGLONG ts = 0;
			Com< IMFSample > s;
			if( FAILED( r->ReadSample( kVideo, 0, nullptr, &flags, &ts, s.Out() ) ) || ( flags & MF_SOURCE_READERF_ERROR ) )
				return false;
			if( ( flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED ) && !Format() )
				return false;
			if( s )
				return Copy( s, ts / 1e7, f );
			if( flags & MF_SOURCE_READERF_ENDOFSTREAM )
				return false;
		}
	}
	Com< IMFSourceReader > r;

private:
	bool Format()
	{
		Com< IMFMediaType > t;
		if( FAILED( r->GetCurrentMediaType( kVideo, t.Out() ) ) )
			return false;
		UINT64 v = 0;
		if( FAILED( t->GetUINT64( MF_MT_FRAME_SIZE, &v ) ) )
			return false;
		bufW = (int)( v >> 32 ), bufH = (int)( v & 0xFFFFFFFF );
		w = bufW, h = bufH, x0 = y0 = 0;
		MFVideoArea area{};
		UINT32 got = 0;
		if( SUCCEEDED( t->GetBlob( MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&area, sizeof( area ), &got ) ) && got == sizeof( area ) &&
		    area.Area.cx > 0 && area.Area.cy > 0 && area.OffsetX.value >= 0 && area.OffsetY.value >= 0 &&
		    area.OffsetX.value + area.Area.cx <= bufW && area.OffsetY.value + area.Area.cy <= bufH )
			x0 = area.OffsetX.value & ~1, y0 = area.OffsetY.value & ~1, w = area.Area.cx, h = area.Area.cy;
		if( !rgb )
			w &= ~1, h &= ~1;
		UINT32 st = 0;
		stride    = SUCCEEDED( t->GetUINT32( MF_MT_DEFAULT_STRIDE, &st ) ) ? (LONG)(INT32)st : rgb ? bufW * 4 : bufW;
		if( SUCCEEDED( t->GetUINT64( MF_MT_PIXEL_ASPECT_RATIO, &v ) ) && ( v >> 32 ) && ( v & 0xFFFFFFFF ) )
			sar = (double)( v >> 32 ) / (double)( v & 0xFFFFFFFF );
		UINT32 u = 0;
		bt709    = SUCCEEDED( t->GetUINT32( MF_MT_YUV_MATRIX, &u ) ) && u ? u != MFVideoTransferMatrix_BT601 : ( h >= 720 || w >= 1280 );
		fullRange = SUCCEEDED( t->GetUINT32( MF_MT_VIDEO_NOMINAL_RANGE, &u ) ) && u == MFNominalRange_0_255;
		return w > 0 && h > 0;
	}
	bool Copy( IMFSample* s, double pts, Frame& f )
	{
		Com< IMFMediaBuffer > b;
		if( FAILED( s->ConvertToContiguousBuffer( b.Out() ) ) )
			return false;
		BYTE* p    = nullptr;
		LONG pitch = 0;
		DWORD len = 0, maxLen = 0;
		Com< IMF2DBuffer > b2;
		const bool two = SUCCEEDED( b->QueryInterface( __uuidof( IMF2DBuffer ), (void**)b2.Out() ) ) && SUCCEEDED( b2->Lock2D( &p, &pitch ) );
		if( !two )
		{
			if( FAILED( b->Lock( &p, &maxLen, &len ) ) )
				return false;
			pitch = stride;
			if( len < (size_t)std::abs( pitch ) * bufH * ( rgb ? 2 : 3 ) / 2 )
			{
				b->Unlock();
				return false;
			}
			if( pitch < 0 )
				p += (size_t)( -pitch ) * ( bufH - 1 );
		}
		f.w = w, f.h = h, f.nv12 = !rgb, f.pts = pts;
		if( rgb )
		{
			f.data.resize( (size_t)w * h * 4 );
			for( int y = 0; y < h; ++y )
			{
				const BYTE* q = p + (ptrdiff_t)pitch * ( y + y0 ) + x0 * 4;
				uint8_t* o    = &f.data[ (size_t)y * w * 4 ];
				for( int x = 0; x < w; ++x, q += 4, o += 4 )
					o[ 0 ] = q[ 2 ], o[ 1 ] = q[ 1 ], o[ 2 ] = q[ 0 ], o[ 3 ] = 255;
			}
		}
		else
		{
			f.data.resize( (size_t)w * h * 3 / 2 );
			for( int y = 0; y < h; ++y )
				std::memcpy( &f.data[ (size_t)y * w ], p + (ptrdiff_t)pitch * ( y + y0 ) + x0, (size_t)w );
			const BYTE* uv = p + (ptrdiff_t)pitch * bufH;
			for( int y = 0; y < h / 2; ++y )
				std::memcpy( &f.data[ (size_t)( h + y ) * w ], uv + (ptrdiff_t)pitch * ( y + y0 / 2 ) + x0, (size_t)w );
		}
		two ? b2->Unlock2D() : b->Unlock();
		return true;
	}
	bool rgb = false;
	int bufW = 0, bufH = 0, w = 0, h = 0, x0 = 0, y0 = 0;
	LONG stride = 0;
};

class MfAudio : public AudioReader
{
public:
	bool Open( const std::string& path )
	{
		if( !OpenReader( path, r ) )
			return false;
		r->SetStreamSelection( (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE );
		if( FAILED( r->SetStreamSelection( kAudio, TRUE ) ) )
			return false;
		Com< IMFMediaType > t;
		if( FAILED( MF().CreateMediaType( t.Out() ) ) )
			return false;
		t->SetGUID( MF_MT_MAJOR_TYPE, MFMediaType_Audio );
		t->SetGUID( MF_MT_SUBTYPE, MFAudioFormat_Float );
		t->SetUINT32( MF_MT_AUDIO_NUM_CHANNELS, 2 );
		t->SetUINT32( MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000 );
		t->SetUINT32( MF_MT_AUDIO_BITS_PER_SAMPLE, 32 );
		t->SetUINT32( MF_MT_AUDIO_BLOCK_ALIGNMENT, 8 );
		t->SetUINT32( MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 48000 * 8 );
		return SUCCEEDED( r->SetCurrentMediaType( kAudio, nullptr, t ) );
	}
	size_t Read( float* out, size_t frames ) override
	{
		size_t got = 0;
		while( got < frames )
		{
			if( pos >= buf.size() && !Fill() )
				break;
			const size_t n = std::min( ( frames - got ) * 2, buf.size() - pos );
			std::memcpy( out + got * 2, &buf[ pos ], n * sizeof( float ) );
			pos += n;
			got += n / 2;
		}
		return got;
	}
	double Duration() override { return ReaderDuration( r ); }

private:
	bool Fill()
	{
		buf.clear();
		pos = 0;
		while( buf.empty() )
		{
			DWORD flags = 0;
			Com< IMFSample > s;
			if( FAILED( r->ReadSample( kAudio, 0, nullptr, &flags, nullptr, s.Out() ) ) || ( flags & MF_SOURCE_READERF_ERROR ) )
				return false;
			if( s )
			{
				Com< IMFMediaBuffer > b;
				BYTE* p   = nullptr;
				DWORD len = 0;
				if( SUCCEEDED( s->ConvertToContiguousBuffer( b.Out() ) ) && SUCCEEDED( b->Lock( &p, nullptr, &len ) ) )
				{
					const float* f = (const float*)p;
					buf.assign( f, f + len / 8 * 2 );
					b->Unlock();
				}
			}
			else if( flags & MF_SOURCE_READERF_ENDOFSTREAM )
				return false;
		}
		return true;
	}
	Com< IMFSourceReader > r;
	std::vector< float > buf;
	size_t pos = 0;
};
}// namespace

MediaThread::MediaThread()
{
	CoInitializeEx( nullptr, COINIT_MULTITHREADED );
}
MediaThread::~MediaThread()
{
	CoUninitialize();
}

std::unique_ptr< VideoReader > NativeVideo( const std::string& path )
{
	std::unique_ptr< MfVideo > v( new MfVideo );
	return v->Open( path ) ? std::move( v ) : nullptr;
}
std::unique_ptr< AudioReader > NativeAudio( const std::string& path )
{
	std::unique_ptr< MfAudio > v( new MfAudio );
	return v->Open( path ) ? std::move( v ) : nullptr;
}
double NativeDuration( const std::string& path, bool audio )
{
	if( audio )
	{
		MfAudio a;
		return a.Open( path ) ? a.Duration() : 0;
	}
	MfVideo v;
	return v.Open( path ) ? ReaderDuration( v.r ) : 0;
}

bool NativeImage( const std::string& path, int& w, int& h, std::vector< uint8_t >& px )
{
	Com< IWICImagingFactory > f;
	Com< IWICBitmapDecoder > d;
	Com< IWICBitmapFrameDecode > fr;
	Com< IWICFormatConverter > c;
	Com< IWICBitmapFlipRotator > rot;
	if( FAILED( CoCreateInstance( CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof( IWICImagingFactory ), (void**)f.Out() ) ) ||
	    FAILED( f->CreateDecoderFromFilename( U8Path( path ).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, d.Out() ) ) ||
	    FAILED( d->GetFrame( 0, fr.Out() ) ) )
		return false;
	int o = 1;
	Com< IWICMetadataQueryReader > q;
	if( SUCCEEDED( fr->GetMetadataQueryReader( q.Out() ) ) )
		for( const wchar_t* key : { L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}" } )
		{
			PROPVARIANT v;
			PropVariantInit( &v );
			if( SUCCEEDED( q->GetMetadataByName( key, &v ) ) && v.vt == VT_UI2 )
				o = v.uiVal;
			PropVariantClear( &v );
		}
	static const int kTurn[ 9 ] = { 0, WICBitmapTransformRotate0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180,
		                            WICBitmapTransformFlipVertical, WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal,
		                            WICBitmapTransformRotate90, WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal,
		                            WICBitmapTransformRotate270 };
	UINT W = 0, H = 0;
	if( FAILED( f->CreateFormatConverter( c.Out() ) ) ||
	    FAILED( c->Initialize( fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom ) ) )
		return false;
	Com< IWICBitmap > bmp;// the rotator reads its source by columns: decode once
	if( FAILED( f->CreateBitmapFromSource( c, WICBitmapCacheOnLoad, bmp.Out() ) ) || FAILED( f->CreateBitmapFlipRotator( rot.Out() ) ) ||
	    FAILED( rot->Initialize( bmp, (WICBitmapTransformOptions)kTurn[ o >= 1 && o <= 8 ? o : 1 ] ) ) || FAILED( rot->GetSize( &W, &H ) ) ||
	    !W || !H || (unsigned long long)W * H * 4 > 0x7FFFFFFFull )
		return false;
	px.resize( (size_t)W * H * 4 );
	w = (int)W, h = (int)H;
	return SUCCEEDED( rot->CopyPixels( nullptr, W * 4, (UINT)px.size(), px.data() ) );
}

}// namespace ssa
