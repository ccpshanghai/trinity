// Copyright © 2026 CCP ehf.
#pragma once

// Diagnostics for the mobile prototypes (prototype-content-update): pipeline creations and the
// time each frame reached the screen, kept in memory and read from Python in one go
// (trinity.DiagSnapshot) after a load or a test. Compiled only with CARBON_DIAGNOSTICS; without
// it the calls are empty inlines and nothing of this is in the library.
//
// Header-only: the AL backends are static libraries linked into trinity, so the function-local
// statics below exist once in the final library. Times are seconds on std::chrono::steady_clock,
// the clock blue.DiagNow returns too.

#include <cstdint>

#if CARBON_DIAGNOSTICS
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#endif

namespace CarbonDiagnosticsAL
{
#if CARBON_DIAGNOSTICS
struct EventRecord
{
	std::string kind;
	double start;
	double end;
};

struct Store
{
	std::mutex lock;
	std::map<std::string, int64_t> counts;
	std::vector<EventRecord> events;
};

inline Store& GetStore()
{
	static Store store;
	return store;
}

inline double Now()
{
	using namespace std::chrono;
	return duration<double>( steady_clock::now().time_since_epoch() ).count();
}

inline void Event( const char* kind, double start, double end )
{
	Store& s = GetStore();
	std::lock_guard<std::mutex> hold( s.lock );
	++s.counts[kind];
	if( s.events.size() < 200000 )
	{
		s.events.push_back( EventRecord{ kind, start, end } );
	}
	else
	{
		++s.counts["events_dropped"];
	}
}
#else
inline double Now() { return 0.0; }
inline void Event( const char*, double, double ) {}
#endif
}
