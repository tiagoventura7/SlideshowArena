#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace ssa
{
/// Appends a line to the plugin log (%TEMP%\SlideshowArena.log or ~/Library/Logs/SlideshowArena.log).
void Log( const char* fmt, ... );

std::filesystem::path U8Path( const std::string& s );
std::string PathToU8( const std::filesystem::path& p );
/// Writes to a temporary file and renames it over the old one.
bool WriteFileAtomic( const std::string& path, const std::string& data );

/// Reads a whole file. UTF-8 path.
bool ReadFile( const std::string& path, std::vector< unsigned char >& out );

struct SystemFont
{
	std::string name;// display name ("Arial Bold") or file stem
	std::string path;
};

/// Installed fonts (Windows registry / macOS & Linux font folders). Cached after the first call.
const std::vector< SystemFont >& ListSystemFonts();

/// Lowercase, only [a-z0-9].
std::string NormalizeName( const std::string& s );

/// Finds the font file for a name like "Arial Black", "Bahnschrift", "Helvetica Neue Light" or a full path.
/// Returns an empty string when nothing matches.
std::string FindFontFile( const std::string& query );

/// Seconds since epoch (wall clock, with fraction). An optional time scale for tests:
/// env SSA_TIME_SCALE=10 makes the plugin's clocks run 10x faster.
double NowEpoch();
double NowSteady();
/// The clock the plugin reads once per frame (NowSteady, or a fixed step in tests: env SSA_FRAME_DT).
double FrameClock();

/// Folder with the slideshows (Documents/SlideshowArena), created on demand. Env SSA_DATA_DIR overrides it (tests).
std::string DataDir();

/// Shows a file in the Explorer / Finder.
void RevealFile( const std::string& path );

#ifdef __APPLE__
int MacOpenUrl( const std::string& url );// 0 = done, otherwise the system's error (MediaMac.mm)
#endif

/// Opens a URL in the default browser.
void OpenUrl( const std::string& url );

}// namespace ssa
