#pragma once
#include "Show.h"
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace ssa
{
/// Which slide is due. Pure logic: no files, no OpenGL, no clock (Update gets the elapsed time).
class Timeline
{
public:
	struct Item
	{
		std::string path;
		double dur = -1;// < 0 = image
	};
	/// One appearance of a file on screen.
	struct Occ
	{
		int uid = 0;// 0 = none
		std::string path;
		bool video = false;
	};

	explicit Timeline( unsigned seed ) : rng( seed ) {}

	/// New files or options. The slide on screen stays when it is still in the list.
	void Configure( const std::vector< Item >& items, const PlanOptions& o );
	/// hold = the slide on screen stays until the first one is ready (otherwise nothing is shown meanwhile).
	void Restart( bool hold = false );
	void Next();
	void Previous();
	void GoTo( const std::string& path );
	void Run( bool on ) { running = on; }
	bool Running() const { return running; }
	/// ready(occ) = its first picture can be shown. A slide that is not ready holds the previous one a little longer.
	void Update( double dt, const std::function< bool( const Occ& ) >& ready );

	const Occ& Current() const { return cur; }
	const Occ& Outgoing() const { return out; }// uid 0 when no transition is running
	const Occ& Upcoming() const { return next; }
	double Time() const { return e; }
	double OutgoingTime() const { return outE; }
	double Blend() const;// 0..1, 1 = no transition running
	bool Finished() const { return finished; }
	int Index() const { return order.empty() ? -1 : pos; }
	double Position() const;
	const Plan& GetPlan() const { return plan; }
	size_t Count() const { return items.size(); }

private:
	std::vector< int > MakeOrder( int first );
	Occ Make( int item );
	void SetNext( int position );
	void FollowUp();
	double ClipOf( int position ) const;
	double PeriodOf( int position ) const;
	void Switch( double carry );

	std::mt19937 rng;
	std::vector< Item > items;
	PlanOptions opt;
	Plan plan;
	std::vector< int > order, nextOrder;// item indexes
	int pos     = 0;
	int nextPos = -1;
	bool nextWraps = false;// next = first of nextOrder
	bool jump      = false;// switch as soon as next is ready
	bool cut       = false;// ... without a transition
	bool running = false, finished = false;
	double e = 0, outE = 0;
	Occ cur, out, next;
	int uids = 0;
};

}// namespace ssa
