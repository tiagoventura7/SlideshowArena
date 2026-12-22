#include "FontAtlas.h"
#include "FallbackFont.h"
#include "Platform.h"
#include <stb_truetype.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ssa
{
std::vector< uint32_t > DecodeUtf8( const std::string& s )
{
	std::vector< uint32_t > out;
	const unsigned char* p = (const unsigned char*)s.data();
	size_t n = s.size(), i = 0;
	while( i < n )
	{
		unsigned c = p[ i ];
		int len    = c < 0x80 ? 1 : ( c >> 5 ) == 6 ? 2 : ( c >> 4 ) == 14 ? 3 : ( c >> 3 ) == 30 ? 4 : 0;
		bool ok    = len > 0 && i + len <= n;
		for( int k = 1; ok && k < len; ++k )
			ok = ( p[ i + k ] & 0xC0 ) == 0x80;
		if( !ok )
		{
			out.push_back( c );// Latin-1
			++i;
			continue;
		}
		uint32_t cp = len == 1 ? c : len == 2 ? ( c & 0x1F ) : len == 3 ? ( c & 0x0F ) : ( c & 0x07 );
		for( int k = 1; k < len; ++k )
			cp = ( cp << 6 ) | ( p[ i + k ] & 0x3F );
		out.push_back( cp );
		i += len;
	}
	return out;
}

// ---------------------------------------------------------------------------
// Felzenszwalb & Huttenlocher squared Euclidean distance transform
// ---------------------------------------------------------------------------
static const float kInf = 1e20f;

static void Edt1d( const float* f, float* d, int n, int* v, float* z )
{
	int k  = 0;
	v[ 0 ] = 0;
	z[ 0 ] = -kInf;
	z[ 1 ] = kInf;
	for( int q = 1; q < n; ++q )
	{
		float s;
		while( true )
		{
			int r = v[ k ];
			s     = ( ( f[ q ] + q * q ) - ( f[ r ] + r * r ) ) / ( 2.0f * q - 2.0f * r );
			if( s <= z[ k ] && k > 0 )
				--k;
			else
				break;
		}
		++k;
		v[ k ]     = q;
		z[ k ]     = s;
		z[ k + 1 ] = kInf;
	}
	k = 0;
	for( int q = 0; q < n; ++q )
	{
		while( z[ k + 1 ] < q )
			++k;
		int r  = v[ k ];
		d[ q ] = ( q - r ) * ( q - r ) + f[ r ];
	}
}

static void Edt2d( std::vector< float >& grid, int w, int h )
{
	int n = std::max( w, h );
	std::vector< float > f( n ), d( n ), z( n + 1 );
	std::vector< int > v( n );
	for( int x = 0; x < w; ++x )
	{
		for( int y = 0; y < h; ++y )
			f[ y ] = grid[ (size_t)y * w + x ];
		Edt1d( f.data(), d.data(), h, v.data(), z.data() );
		for( int y = 0; y < h; ++y )
			grid[ (size_t)y * w + x ] = d[ y ];
	}
	for( int y = 0; y < h; ++y )
	{
		Edt1d( &grid[ (size_t)y * w ], d.data(), w, v.data(), z.data() );
		std::memcpy( &grid[ (size_t)y * w ], d.data(), sizeof( float ) * w );
	}
}

// ---------------------------------------------------------------------------

FontAtlas::FontAtlas() :
	info( new stbtt_fontinfo() ),
	fallback( new stbtt_fontinfo() )
{
	if( stbtt_InitFont( fallback.get(), kFallbackFont, 0 ) )
		fallbackScaleEm = stbtt_ScaleForMappingEmToPixels( fallback.get(), 1.0f );
	else
		fallback.reset();
}

FontAtlas::~FontAtlas() = default;

void FontAtlas::Reset()
{
	glyphs.clear();
	pixels.assign( (size_t)kAtlasSize * kAtlasSize, 0 );
	shelfX = shelfY = 1;
	shelfH          = 0;
	dirty           = true;
	dirtyY0         = 0;
	dirtyY1         = kAtlasSize;
}

static std::string NameString( const stbtt_fontinfo* f, int nameId )
{
	int len       = 0;
	const char* s = stbtt_GetFontNameString( f, &len, STBTT_PLATFORM_ID_MICROSOFT, STBTT_MS_EID_UNICODE_BMP, STBTT_MS_LANG_ENGLISH, nameId );
	if( s && len > 0 )
	{
		std::string r;
		for( int i = 0; i + 1 < len; i += 2 )
			r += (char)( (unsigned char)s[ i ] == 0 ? s[ i + 1 ] : '?' );
		return r;
	}
	s = stbtt_GetFontNameString( f, &len, STBTT_PLATFORM_ID_MAC, STBTT_MAC_EID_ROMAN, STBTT_MAC_LANG_ENGLISH, nameId );
	return s && len > 0 ? std::string( s, (size_t)len ) : std::string();
}

bool FontAtlas::InitFont( int offset )
{
	if( offset < 0 || !stbtt_InitFont( info.get(), fileData.data(), offset ) )
		return false;
	scaleEm = stbtt_ScaleForMappingEmToPixels( info.get(), 1.0f );
	int a, d, g;
	stbtt_GetFontVMetrics( info.get(), &a, &d, &g );
	ascent  = a * scaleEm;
	descent = d * scaleEm;
	lineGap = g * scaleEm;
	if( ascent <= 0.1f || ascent > 3.0f )
		ascent = 0.8f, descent = -0.2f;

	int x0, y0, x1, y1;
	if( stbtt_GetCodepointBox( info.get(), '0', &x0, &y0, &x1, &y1 ) )
		digitTop = y1 * scaleEm;
	else
		digitTop = ascent * 0.9f;
	digitAdvance = 0.3f;
	for( int c = '0'; c <= '9'; ++c )
	{
		int adv, lsb;
		stbtt_GetCodepointHMetrics( info.get(), c, &adv, &lsb );
		digitAdvance = std::max( digitAdvance, adv * scaleEm );
	}
	Reset();
	return true;
}

bool FontAtlas::LoadFile( const std::string& path, const std::string& wantedFace )
{
	std::vector< unsigned char > data;
	if( !ReadFile( path, data ) )
		return false;
	fileData = std::move( data );
	int faces = stbtt_GetNumberOfFonts( fileData.data() );
	if( faces <= 0 )
		faces = 1;
	int bestIndex = 0, bestScore = -1;
	std::string want = NormalizeName( wantedFace );
	for( int i = 0; i < faces && i < 64; ++i )
	{
		stbtt_fontinfo fi;
		int off = stbtt_GetFontOffsetForIndex( fileData.data(), i );
		if( off < 0 || !stbtt_InitFont( &fi, fileData.data(), off ) )
			continue;
		std::string full = NormalizeName( NameString( &fi, 4 ) );
		std::string fam  = NormalizeName( NameString( &fi, 1 ) );
		std::string sub  = NormalizeName( NameString( &fi, 2 ) );
		std::string tfam = NormalizeName( NameString( &fi, 16 ) );// typographic family
		std::string tsub = NormalizeName( NameString( &fi, 17 ) );
		int score        = 0;
		if( !want.empty() )
		{
			if( full == want || fam + sub == want || ( !tfam.empty() && tfam + tsub == want ) )
				score = 10;
			else if( fam == want && ( sub == "regular" || sub == "roman" || sub == "book" ) )
				score = 8;
			else if( fam == want || tfam == want )
				score = 5;
			else if( !full.empty() && full.compare( 0, want.size(), want ) == 0 )
				score = 3;
		}
		if( score > bestScore )
			bestScore = score, bestIndex = i;
	}
	// A collection found through a prefix match ("Helvetica Neue Light" -> HelveticaNeue.ttc)
	// must actually contain the requested face.
	std::string stem = path.substr( path.find_last_of( "/\\" ) + 1 );
	stem             = NormalizeName( stem.substr( 0, stem.find_last_of( '.' ) ) );
	if( faces > 1 && bestScore <= 0 && !want.empty() && stem != want )
		return false;
	return InitFont( stbtt_GetFontOffsetForIndex( fileData.data(), bestIndex ) );
}

std::string FontAtlas::Load( const std::vector< std::string >& candidates )
{
	for( const auto& c : candidates )
	{
		if( c.empty() )
			continue;
		std::string path = FindFontFile( c );
		if( !path.empty() && LoadFile( path, c ) )
		{
			// Skip fonts without basic Latin letters and digits (symbol / non-Latin fonts).
			int missing = 0;
			for( int ch : { 'A', 'E', 'a', 'e', '0', '5' } )
				missing += stbtt_FindGlyphIndex( info.get(), ch ) == 0;
			if( missing > 0 )
			{
				Log( "font '%s' -> %s has no Latin letters/digits, skipped", c.c_str(), path.c_str() );
				continue;
			}
			Log( "font '%s' -> %s", c.c_str(), path.c_str() );
			loadedName = c;
			return c;
		}
		Log( "font '%s' not found", c.c_str() );
	}
	fileData.assign( kFallbackFont, kFallbackFont + kFallbackFontSize );
	InitFont( 0 );
	loadedName = "(built-in)";
	return loadedName;
}

float FontAtlas::Kern( uint32_t a, uint32_t b )
{
	if( fileData.empty() )
		return 0;
	return stbtt_GetCodepointKernAdvance( info.get(), (int)a, (int)b ) * scaleEm;
}

bool FontAtlas::Pack( int w, int h, int& x, int& y )
{
	if( shelfX + w + 1 > kAtlasSize )
	{
		shelfX = 1;
		shelfY += shelfH + 1;
		shelfH = 0;
	}
	if( shelfY + h + 1 > kAtlasSize || w + 2 > kAtlasSize )
		return false;
	x = shelfX;
	y = shelfY;
	shelfX += w + 1;
	shelfH = std::max( shelfH, h );
	return true;
}

const Glyph& FontAtlas::Get( uint32_t cp )
{
	auto it = glyphs.find( cp );
	if( it != glyphs.end() )
		return it->second;

	static Glyph none;
	if( fileData.empty() )
		return none;

	Glyph g;
	stbtt_fontinfo* fi = info.get();
	float unitEm       = scaleEm;
	int gi             = stbtt_FindGlyphIndex( fi, (int)cp );
	if( gi == 0 && cp == 0xA0 )
		gi = stbtt_FindGlyphIndex( fi, ' ' );
	if( gi == 0 && cp > ' ' && fallback )
	{
		int fgi = stbtt_FindGlyphIndex( fallback.get(), (int)cp );
		if( fgi )
			fi = fallback.get(), unitEm = fallbackScaleEm, gi = fgi;
	}
	int adv, lsb;
	stbtt_GetGlyphHMetrics( fi, gi, &adv, &lsb );
	g.advance = adv * unitEm;

	const float E  = (float)( kEmPx * kSuper );// hi-res pixels per em
	const float sc = unitEm * E;
	int ix0, iy0, ix1, iy1;
	stbtt_GetGlyphBitmapBox( fi, gi, sc, sc, &ix0, &iy0, &ix1, &iy1 );
	int bw = ix1 - ix0, bh = iy1 - iy0;
	if( bw > 0 && bh > 0 && !stbtt_IsGlyphEmpty( fi, gi ) )
	{
		const int pad = kSpreadPx * kSuper;
		int W         = bw + 2 * pad, H = bh + 2 * pad;
		W             = ( W + kSuper - 1 ) / kSuper * kSuper;
		H             = ( H + kSuper - 1 ) / kSuper * kSuper;
		int w = W / kSuper, h = H / kSuper;

		int ax, ay;
		if( !Pack( w, h, ax, ay ) )
		{
			// Atlas full: start over (glyphs get re-added on demand).
			Log( "font atlas full, resetting" );
			Reset();
			Pack( w, h, ax, ay );
		}

		std::vector< unsigned char > bmp( (size_t)W * H, 0 );
		stbtt_MakeGlyphBitmap( fi, &bmp[ (size_t)pad * W + pad ], bw, bh, W, sc, sc, gi );

		std::vector< float > in( (size_t)W * H ), out( (size_t)W * H );
		for( size_t i = 0; i < bmp.size(); ++i )
		{
			bool inside = bmp[ i ] >= 128;
			out[ i ]    = inside ? 0.0f : kInf;
			in[ i ]     = inside ? kInf : 0.0f;
		}
		Edt2d( out, W, H );
		Edt2d( in, W, H );

		for( int y = 0; y < h; ++y )
			for( int x = 0; x < w; ++x )
			{
				float sum = 0;
				for( int sy = 0; sy < kSuper; ++sy )
					for( int sx = 0; sx < kSuper; ++sx )
					{
						size_t i = (size_t)( y * kSuper + sy ) * W + ( x * kSuper + sx );
						float sd = in[ i ] > 0 ? std::sqrt( in[ i ] ) - 0.5f : -( std::sqrt( out[ i ] ) - 0.5f );
						sum += sd;
					}
				float d = sum / ( kSuper * kSuper ) / kSuper;// final pixels, > 0 inside
				float v = 0.5f + d / ( 2.0f * kSpreadPx );
				pixels[ (size_t)( ay + y ) * kAtlasSize + ax + x ] = (unsigned char)std::clamp( (int)std::lround( v * 255.0f ), 0, 255 );
			}

		g.pl    = ( ix0 - pad ) / E;
		g.pr    = g.pl + W / E;
		g.pt    = -( iy0 - pad ) / E;
		g.pb    = g.pt - H / E;
		g.u0    = (float)ax / kAtlasSize;
		g.u1    = (float)( ax + w ) / kAtlasSize;
		g.v0    = (float)( ay + h ) / kAtlasSize;// bottom
		g.v1    = (float)ay / kAtlasSize;        // top
		g.empty = false;
		if( !dirty )
			dirtyY0 = ay, dirtyY1 = ay + h;
		else
			dirtyY0 = std::min( dirtyY0, ay ), dirtyY1 = std::max( dirtyY1, ay + h );
		dirty = true;
	}
	return glyphs.emplace( cp, g ).first->second;
}

GLuint FontAtlas::Texture()
{
	if( !tex )
	{
		glGenTextures( 1, &tex );
		glBindTexture( GL_TEXTURE_2D, tex );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
		glTexImage2D( GL_TEXTURE_2D, 0, GL_R8, kAtlasSize, kAtlasSize, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr );
		dirty   = true;
		dirtyY0 = 0;
		dirtyY1 = kAtlasSize;
	}
	if( dirty && !pixels.empty() )
	{
		glBindTexture( GL_TEXTURE_2D, tex );
		glPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
		glPixelStorei( GL_UNPACK_ROW_LENGTH, 0 );
		int y0 = std::clamp( dirtyY0, 0, kAtlasSize ), y1 = std::clamp( dirtyY1, 0, kAtlasSize );
		if( y1 > y0 )
			glTexSubImage2D( GL_TEXTURE_2D, 0, 0, y0, kAtlasSize, y1 - y0, GL_RED, GL_UNSIGNED_BYTE, &pixels[ (size_t)y0 * kAtlasSize ] );
		glPixelStorei( GL_UNPACK_ALIGNMENT, 4 );
		glBindTexture( GL_TEXTURE_2D, 0 );
		dirty = false;
	}
	return tex;
}

void FontAtlas::ReleaseGL()
{
	if( tex )
		glDeleteTextures( 1, &tex );
	tex   = 0;
	dirty = true;
	dirtyY0 = 0;
	dirtyY1 = kAtlasSize;
}

}// namespace ssa
