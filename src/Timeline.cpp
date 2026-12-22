#include "Timeline.h"
#include <algorithm>
#include <numeric>

namespace ssa
{
std::vector< int > Timeline::MakeOrder( int first )
{
	std::vector< int > o( items.size() );
	std::iota( o.begin(), o.end(), 0 );
	if( opt.shuffle )
	{
		std::shuffle( o.begin(), o.end(), rng );
		if( first >= 0 )
			std::iter_swap( o.begin(), std::find( o.begin(), o.end(), first ) );
	}
	return o;
}

Timeline::Occ Timeline::Make( int item )
{
	Occ x;
	x.uid   = ++uids;
	x.path  = items[ item ].path;
	x.video = items[ item ].dur >= 0;
	return x;
}

double Timeline::ClipOf( int p ) const
{
	return p >= 0 && p < (int)order.size() ? plan.clips[ order[ p ] ] : 0;
}
double Timeline::PeriodOf( int p ) const
{
	const double c = ClipOf( p );
	return p == (int)order.size() - 1 && !opt.loop ? c : std::max( 0.3, c - plan.trans );
}

void Timeline::SetNext( int p )
{
	nextPos   = p;
	nextWraps = false;
	next      = p >= 0 ? Make( order[ p ] ) : Occ();
}

// the slide after the current one
void Timeline::FollowUp()
{
	jump = cut = false;
	if( items.empty() || ( items.size() == 1 && items[ 0 ].dur < 0 ) )// one picture just stays
		return SetNext( -1 );
	if( pos + 1 < (int)order.size() )
		return SetNext( pos + 1 );
	if( !opt.loop )
		return SetNext( -1 );
	nextOrder = MakeOrder( -1 );
	if( nextOrder.size() > 1 && nextOrder[ 0 ] == order[ pos ] )
		std::swap( nextOrder[ 0 ], nextOrder.back() );// not the same picture twice in a row
	next      = Make( nextOrder[ 0 ] );
	nextPos   = 0;
	nextWraps = true;
}

void Timeline::Configure( const std::vector< Item >& it, const PlanOptions& o )
{
	bool sameFiles = it.size() == items.size();
	for( size_t i = 0; sameFiles && i < it.size(); ++i )
		sameFiles = it[ i ].path == items[ i ].path && ( it[ i ].dur < 0 ) == ( items[ i ].dur < 0 );
	const bool reorder = !sameFiles || o.shuffle != opt.shuffle;
	const bool relink  = reorder || o.loop != opt.loop;
	const int oldPos   = pos;
	items              = it;
	opt                = o;
	std::vector< double > d;
	for( auto& x : items )
		d.push_back( x.dur );
	plan = MakePlan( d, o );

	if( items.empty() )
	{
		order.clear();
		cur = out = next = Occ();
		pos = 0, nextPos = -1, e = 0, finished = false, jump = false;
		return;
	}
	if( !cur.uid )
	{
		order = MakeOrder( -1 );
		pos   = 0;
		cur   = Make( order[ 0 ] );
		e     = 0;
		FollowUp();
		return;
	}
	if( reorder )
	{
		int now = -1;
		for( size_t i = 0; i < items.size(); ++i )
			if( items[ i ].path == cur.path )
				now = (int)i;
		order = MakeOrder( now );
		if( now >= 0 )
			pos = (int)( std::find( order.begin(), order.end(), now ) - order.begin() );
		else
		{
			// the slide on screen was removed: the one that took its place comes in now
			int p = std::min( oldPos, (int)order.size() - 1 );
			pos   = p;
			SetNext( p );
			jump = true;
			finished = false;
			return;
		}
	}
	if( relink )
	{
		if( opt.loop )
			finished = false;
		FollowUp();
	}
}

void Timeline::Restart( bool hold )
{
	finished = false;
	if( items.empty() )
		return;
	order = MakeOrder( -1 );
	if( hold && cur.uid )
	{
		SetNext( 0 );
		jump = cut = true;
		return;
	}
	pos   = 0;
	out   = Occ();
	if( !( e == 0 && cur.uid && cur.path == items[ order[ 0 ] ].path ) )
		cur = Make( order[ 0 ] );
	e = outE = 0;
	FollowUp();
}

void Timeline::Next()
{
	if( items.size() < 2 && !next.uid )
		return;
	if( jump )// pressed again before the slide came in: one further
	{
		if( !nextWraps )
		{
			SetNext( ( nextPos + 1 ) % (int)order.size() );
			jump = true;
		}
		return;
	}
	if( !next.uid )
		SetNext( 0 );// the end of a list that does not loop: from the top
	jump = true;
}

void Timeline::Previous()
{
	if( items.size() < 2 )
		return;
	const int n    = (int)order.size();
	const int from = jump && !nextWraps ? nextPos : pos;
	SetNext( ( from + n - 1 ) % n );
	jump = true;
}

void Timeline::GoTo( const std::string& path )
{
	for( size_t p = 0; p < order.size(); ++p )
		if( items[ order[ p ] ].path == path )
		{
			SetNext( (int)p );
			jump = true;
			return;
		}
}

void Timeline::Switch( double carry )
{
	out  = plan.trans > 0 && !cut ? cur : Occ();
	cut  = false;
	outE = e;
	if( nextWraps )
		order = nextOrder;
	cur      = next;
	pos      = nextPos;
	e        = carry;
	finished = false;
	FollowUp();
}

void Timeline::Update( double dt, const std::function< bool( const Occ& ) >& ready )
{
	if( !cur.uid )
		return;
	if( running && !finished && ready( cur ) )
	{
		e += dt;
		if( out.uid )
			outE += dt;
	}
	if( out.uid && Blend() >= 1 )
		out = Occ();
	if( jump )
	{
		if( ready( next ) )
			Switch( 0 );
		return;
	}
	if( !running || finished )
		return;
	const double period = PeriodOf( pos );
	if( e < period )
		return;
	if( !next.uid )
	{
		// a single picture that loops stays forever; a list without loop ends on its last slide
		if( !opt.loop )
			finished = true;
		return;
	}
	if( ready( next ) )
	{
		const double late = e - period;
		Switch( late < 0.25 ? late : 0 );
	}
}

double Timeline::Blend() const
{
	if( !out.uid || plan.trans <= 0 )
		return 1;
	return std::min( 1.0, e / plan.trans );
}

double Timeline::Position() const
{
	double s = 0;
	for( int p = 0; p < pos; ++p )
		s += PeriodOf( p );
	return std::min( plan.total, s + std::min( e, std::max( ClipOf( pos ), 0.0 ) ) );
}

}// namespace ssa
