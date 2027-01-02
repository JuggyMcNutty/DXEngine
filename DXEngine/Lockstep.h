#pragma once

#include <chrono>
#include <string>

class UActor;
class ULevel;
class UObject;

// The harness's lockstep (docs/DEVELOPMENT.md, lockstep; --lockstep=<file>):
// the engine on a clock of its own, 1/64 s a frame and 0.4 s for the first
// after a map's load, its random numbers begun again at each level tick and
// each actor's, and every property of the level's dynamic actors that a tick
// changed written to the file. tools/dxcap/lockstep/lockstep.c holds the
// original to the same, so the two files are compared tick by tick.
class Lockstep
{
public:
	static bool On;

	static void Start(const std::string& path);
	// The steady clock, or lockstep's
	static std::chrono::steady_clock::time_point Now()
	{
		return On ? Clock : std::chrono::steady_clock::now();
	}
	// The date the level is told: one noon, in either engine
	static std::chrono::system_clock::time_point Date();
	// The frame's time, and the clock moved past it once the frame is done
	static float FrameTime();
	static void MapLoad();
	static void BeginLevel(ULevel* level, bool game);
	static void EndLevel(ULevel* level, bool game);
	static unsigned int BeginActor(UActor* actor);
	static void EndActor(UActor* actor, unsigned int kept);
	// A line of the harness's own, for --actor: what a reach test found
	static void Note(UObject* object, const char* format, ...);
	// LOCKSTEP_TRACE's actor ticks: each hit of what it traces is noted
	static bool Tracing();
	// LOCKSTEP_FILED's actors: each filing in the collision hash is noted
	static void Filed(UActor* actor);
	static UActor* Ticking;
	// LOCKSTEP_DRAWN's actor: each piece of its occlusion proxy the walk
	// tests is written (VisibleFrame::TestFragment)
	static bool Drawing(UActor* actor);
	static void DrawnLine(const std::string& line);
	// LOCKSTEP_ROW's row of the frame, each surface's span of it written on
	// the tick LOCKSTEP_ROWTICK, or -1
	// (asked for each node and polygon of the walk, so off without a call)
	static int DrawnRow() { return On ? AskedRow() : -1; }
	static void Event(UObject* object, const std::string& name);

private:
	static int AskedRow();
	static std::chrono::steady_clock::time_point Clock;
};
