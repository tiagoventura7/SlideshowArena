#pragma once
#include <FFGLSDK.h>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct stbtt_fontinfo;

namespace ssa
{
/// A glyph in the signed-distance-field atlas. All metrics are in em (1.0 = font size), y up from the baseline.
struct Glyph
{
	float advance = 0;
	float pl = 0, pb = 0, pr = 0, pt = 0;// plane bounds (quad around the glyph incl. SDF padding)
	float u0 = 0, v0 = 0, u1 = 0, v1 = 0;// atlas uv
	bool empty = true;
};

/// A TrueType/OpenType font rendered on demand into a single-channel SDF atlas texture.
class FontAtlas
{
public:
	static constexpr int kEmPx      = 96;  // SDF resolution of 1 em
	static constexpr int kSpreadPx  = 12;  // distance range (each side) in atlas pixels
	static constexpr int kSuper     = 3;   // supersampling used to build the field
	static constexpr int kAtlasSize = 2048;
	static float SpreadEm() { return (float)kSpreadPx / (float)kEmPx; }

	FontAtlas();
	~FontAtlas();

	/// Tries each name (font name or path) in order; falls back to the embedded font. Returns the name used.
	std::string Load( const std::vector< std::string >& candidates );
	const std::string& LoadedName() const { return loadedName; }

	const Glyph& Get( uint32_t codepoint );
	float Kern( uint32_t a, uint32_t b );

	float ascent = 0.8f, descent = -0.2f, lineGap = 0;
	float digitTop = 0.72f;     // top of '0' in em
	float digitAdvance = 0.6f;  // widest digit advance (tabular figures)

	/// Uploads new glyphs. Must be called with the GL context current. Returns the texture.
	GLuint Texture();
	void ReleaseGL();

private:
	bool LoadFile( const std::string& path, const std::string& wantedFace );
	bool InitFont( int offset );
	bool Pack( int w, int h, int& x, int& y );
	void Reset();

	std::vector< unsigned char > fileData;
	std::unique_ptr< stbtt_fontinfo > info;
	float scaleEm = 1;// font units -> em
	std::unique_ptr< stbtt_fontinfo > fallback;// built-in font for characters the chosen font lacks
	float fallbackScaleEm = 1;
	std::string loadedName;

	std::unordered_map< uint32_t, Glyph > glyphs;
	std::vector< unsigned char > pixels;// kAtlasSize^2
	int shelfX = 1, shelfY = 1, shelfH = 0;
	bool dirty = true;
	int dirtyY0 = 0, dirtyY1 = kAtlasSize;
	GLuint tex = 0;
};

/// Decodes UTF-8 (invalid bytes are taken as Latin-1).
std::vector< uint32_t > DecodeUtf8( const std::string& s );

}// namespace ssa
