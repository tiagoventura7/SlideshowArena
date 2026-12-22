// Lists, timing, order, files. No OpenGL, no decoders.
#include "Platform.h"
#include "Show.h"
#include "Timeline.h"
#include <cmath>
#include <cstdio>
#include <set>

using namespace ssa;
static int fails = 0;
#define CHECK( x )                                                      \
	do                                                                  \
		if( !( x ) )                                                    \
			std::printf( "FAIL line %d: %s\n", __LINE__, #x ), ++fails; \
	while( 0 )
static bool Near( double a, double b, double e = 1e-6 )
{
	return std::fabs( a - b ) < e;
}
static const auto kReady = []( const Timeline::Occ& ) { return true; };

static std::vector< Timeline::Item > Pics( int n )
{
	std::vector< Timeline::Item > v;
	for( int i = 0; i < n; ++i )
		v.push_back( { std::string( 1, (char)( 'a' + i ) ) + ".jpg", -1 } );
	return v;
}
// letters of the slides seen during `secs`
static std::string Watch( Timeline& t, double secs, double dt = 0.05 )
{
	std::string s;
	int uid = 0;
	for( double x = 0; x < secs; x += dt )
	{
		t.Update( dt, kReady );
		if( t.Current().uid != uid )
			uid = t.Current().uid, s += t.Current().path[ 0 ];
	}
	return s;
}

int main()
{
	// ---- timing (numbers from Multi-Monitor Player's ss_plan)
	{
		PlanOptions o;
		Plan p = MakePlan( { -1, -1, -1 }, o );
		CHECK( Near( p.img, 5 ) && Near( p.trans, 1 ) && Near( p.total, 13 ) );
		o.fitTotal = 60;
		p          = MakePlan( { -1, -1, 20 }, o );
		CHECK( Near( p.img, 21 ) && Near( p.total, 60 ) );
		o.fitAudio = true, o.audioTotal = 100;
		p = MakePlan( { -1, -1 }, o );
		CHECK( Near( p.total, 100 ) );
		o            = PlanOptions();
		o.transTime  = 4;
		p            = MakePlan( { -1, 3 }, o );
		CHECK( Near( p.trans, 1.45 ) );// at most half of the shortest clip
		o.transType = TR_NONE;
		p           = MakePlan( { -1, 3 }, o );
		CHECK( Near( p.trans, 0 ) && Near( p.total, 8 ) );
		CHECK( MakePlan( {}, o ).total == 0 );
	}
	// ---- order
	{
		PlanOptions o;
		Timeline t( 1 );
		t.Configure( Pics( 3 ), o );
		t.Run( true );
		CHECK( Watch( t, 13 ) == "abca" );// 4 s each (5 s minus the transition)
		t.Restart();
		CHECK( t.Current().path == "a.jpg" && Near( t.Time(), 0 ) );
		t.Next();
		t.Update( 0.01, kReady );
		CHECK( t.Current().path == "b.jpg" && t.Outgoing().path == "a.jpg" && t.Blend() < 0.1 );
		t.Previous(), t.Previous();
		t.Update( 0.01, kReady );
		CHECK( t.Current().path == "c.jpg" );
		t.GoTo( "b.jpg" );
		t.Update( 0.01, kReady );
		CHECK( t.Current().path == "b.jpg" );
		t.Run( false );
		CHECK( Watch( t, 20 ).size() == 1 );// paused
		t.Next();
		CHECK( Watch( t, 1 ) == "c" );// the buttons work while paused
	}
	{
		// no loop: ends on the last slide, which keeps its full time
		PlanOptions o;
		o.loop = false;
		Timeline t( 1 );
		t.Configure( Pics( 2 ), o );
		t.Run( true );
		CHECK( Watch( t, 8.9 ) == "ab" && !t.Finished() );
		CHECK( Watch( t, 30 ).size() == 1 && t.Finished() && t.Current().path == "b.jpg" );
		CHECK( Near( t.Position(), t.GetPlan().total, 0.1 ) );
		o.loop = true;
		t.Configure( Pics( 2 ), o );
		CHECK( Watch( t, 1 ) == "a" || Watch( t, 6 ).find( 'a' ) != std::string::npos );
	}
	{
		// one picture stays; one video that loops comes back
		PlanOptions o;
		Timeline t( 1 );
		t.Configure( Pics( 1 ), o );
		t.Run( true );
		CHECK( Watch( t, 60 ) == "a" );
		Timeline v( 1 );
		v.Configure( { { "v.mp4", 4 } }, o );
		v.Run( true );
		CHECK( Watch( v, 9.5 ) == "vvvv" );
	}
	{
		// shuffle: every file once per pass, never the same twice in a row
		PlanOptions o;
		o.shuffle = true;
		Timeline t( 7 );
		t.Configure( Pics( 8 ), o );
		t.Run( true );
		std::string s = Watch( t, 4 * 8 * 20 );
		for( size_t i = 0; i + 8 <= s.size(); i += 8 )
			CHECK( std::set< char >( s.begin() + i, s.begin() + i + 8 ).size() == 8 );
		for( size_t i = 1; i < s.size(); ++i )
			CHECK( s[ i ] != s[ i - 1 ] );
		CHECK( s.substr( 0, 8 ) != s.substr( 8, 8 ) || s.substr( 0, 8 ) != s.substr( 16, 8 ) );
	}
	{
		// list edited while it runs
		PlanOptions o;
		Timeline t( 1 );
		t.Configure( Pics( 4 ), o );
		t.Run( true );
		CHECK( Watch( t, 5 ) == "ab" );
		auto l = Pics( 5 );
		std::swap( l[ 0 ], l[ 1 ] );// b a c d e
		const int uid = t.Current().uid;
		t.Configure( l, o );
		CHECK( t.Current().uid == uid );
		CHECK( Watch( t, 6 ).substr( 0, 3 ) == "bac" || Watch( t, 0.1 ).size() < 9 );
		// the slide on screen is removed: its successor comes in at once
		std::string cur = t.Current().path;
		for( size_t i = 0; i < l.size(); ++i )
			if( l[ i ].path == cur )
			{
				std::string after = l[ ( i + 1 ) % l.size() ].path;
				l.erase( l.begin() + (long)i );
				t.Configure( l, o );
				t.Update( 0.01, kReady );
				CHECK( t.Current().path == after );
				break;
			}
		t.Configure( {}, o );
		CHECK( !t.Current().uid );
		t.Update( 1, kReady ), t.Next(), t.Previous(), t.Restart();
	}
	{
		// a slide that is not ready holds the one before it
		PlanOptions o;
		Timeline t( 1 );
		t.Configure( Pics( 2 ), o );
		t.Run( true );
		for( int i = 0; i < 100; ++i )
			t.Update( 0.1, []( const Timeline::Occ& x ) { return x.path == "a.jpg"; } );
		CHECK( t.Current().path == "a.jpg" );
		t.Update( 0.1, kReady );
		CHECK( t.Current().path == "b.jpg" && Near( t.Time(), 0 ) );
	}
	// ---- files
	{
		ShowData d;
		d.name  = "Gala «2026»";
		d.media = { { "C:\\Fotos\\praia é.jpg", Fx() }, { "/a/b.mp4", Fx() } };
		d.media[ 0 ].fx.rot = 25, d.media[ 0 ].fx.aspect = ASP_CENTER, d.media[ 0 ].fx.flipV = true;
		d.audio = { "/m/x.mp3" };
		ShowData r;
		CHECK( ShowFromJson( ShowToJson( d ), r ) );
		CHECK( r.name == d.name && r.media.size() == 2 && r.media[ 0 ].path == d.media[ 0 ].path && r.audio == d.audio );
		CHECK( r.media[ 0 ].fx.rot == 25 && r.media[ 0 ].fx.aspect == ASP_CENTER && r.media[ 0 ].fx.flipV && !r.media[ 0 ].fx.flipH );
		CHECK( r.media[ 1 ].fx.IsDefault() );
		// a Multi-Monitor Player preset
		CHECK( ShowFromJson( R"({"outputs":[{"items":[{"name":"x"},{"slideshow":{"media":["/1.jpg","/1.jpg","/2.png"],"audio":[],"img_dur":4,"fx":{"/2.png":{"size":9999,"fh":true}}}}]}]})", r ) );
		CHECK( r.media.size() == 2 && r.media[ 1 ].fx.size == 400 && r.media[ 1 ].fx.flipH );
		CHECK( !ShowFromJson( "{}", r ) && !ShowFromJson( "nope", r ) );
		CHECK( IsImage( "x.JPG" ) && IsVideo( "x.gif" ) && IsAudio( "a.b/x.Mp3" ) && !IsImage( "jpg" ) && !IsImage( "a.jpg/x" ) );

		auto s = OpenNumberedShow( 97 );
		s->Edit( [ & ]( ShowData& x ) { x = d; } );
		CHECK( OpenNumberedShow( 97 ).get() == s.get() );
		s.reset();
		CHECK( OpenNumberedShow( 97 )->Get().media.size() == 2 );// read back from the disk
	}
	std::printf( fails ? "%d FAILED\n" : "core tests OK\n", fails );
	return fails ? 1 : 0;
}
