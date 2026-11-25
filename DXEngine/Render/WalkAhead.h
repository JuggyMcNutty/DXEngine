#pragma once

#include "BspClipper.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

class VisibleFrame;
class UModel;
class BspNode;

// The visibility walk's geometry worked out ahead of it on the scene's
// workers. A view's walk visits much what its last walk did, in the same
// order, front to back: the workers take the nodes the last one visited, in
// that order, and project each one's box and, where its box passed then,
// the level's polygons on its plane that face the eye, as the clipper would
// (BspClipper::ProjectBox, ProjectPolygon): what reads the view alone, some
// two thirds of a walk's time. The walk takes each one that is ready and
// works out any other itself, and makes every test and fill of the grid
// itself, in its own order, so that it decides as it would alone; nothing a
// worker works out reads the grid. A frame the renderer keeps (the main
// view's, a ViewportWindow's) has a last walk; a portal's, made anew for
// each draw, none, and works it all out itself, as does a walk STAT
// OCCLUSION times, one with no workers, and any with DXE_WALK_AHEAD=0.
class WalkAhead
{
public:
	WalkAhead();
	~WalkAhead();
	WalkAhead(const WalkAhead&) = delete;
	WalkAhead& operator=(const WalkAhead&) = delete;

	// Before the walk, its view set up: the workers given the last walk's
	// nodes. After it: their phase ended, this walk's nodes kept.
	void Begin(VisibleFrame* frame);
	void End();

	// The walk's: a node of the level's own visited, in order, and whether
	// its box passed
	void Visited(int node, bool passed)
	{
		if (Recording)
			This.push_back({ node, passed });
	}

	// A node's box, a level polygon's rows, ready; else none, for the walk
	// to work out
	const BspClipper::BoxRect* Box(int node) const;
	const BspClipper::PolygonRows* Polygon(int node) const;

private:
	struct Visit
	{
		int Node;
		bool Passed;
	};
	// A node's slots in this walk: its box's, its polygon's, by this walk's id
	struct NodeSlots
	{
		uint32_t Walk = 0;
		int32_t Box = -1;
		int32_t Poly = -1;
	};
	struct BoxSlot
	{
		std::atomic<uint32_t> Ready{ 0 };
		BspClipper::BoxRect Rect;
	};
	struct PolySlot
	{
		std::atomic<uint32_t> Ready{ 0 };
		int32_t Node = -1;
		BspClipper::PolygonRows Rows;
	};

	void Work(int chunk, int thread);
	static bool Faces(UModel* model, const BspNode& node, const vec4& eye);

	enum { ChunkNodes = 8 };

	std::vector<Visit> Last, This;
	bool Recording = false;
	bool Active = false;
	uint32_t WalkID = 0;

	// What the last walk was of: its level's model and node count, its
	// mirroring
	UModel* LastModel = nullptr;
	size_t LastNodeCount = 0;
	bool LastMirror = false;

	// This walk's view and level, read by the workers
	VisibleFrame* Frame = nullptr;
	UModel* Model = nullptr;
	const BspNode* Nodes = nullptr;
	bool Mirror = false;
	float Sample = 0.5f;

	std::unique_ptr<NodeSlots[]> Map;
	size_t MapSize = 0;
	std::unique_ptr<BoxSlot[]> Boxes;
	size_t BoxCapacity = 0;
	std::unique_ptr<PolySlot[]> Polys;
	size_t PolyCapacity = 0;
	std::vector<int32_t> PolyFirst, PolyCount;

	// The polygons' rows' ends, made by the workers in turn, each first into
	// its thread's own scratch
	std::unique_ptr<int32_t[]> Ends;
	size_t EndsCapacity = 0;
	std::atomic<size_t> EndsUsed{ 0 };
	size_t LastEndsUsed = 0;
	std::vector<std::unique_ptr<int32_t[]>> Scratch;
	size_t ScratchSize = 0;

	std::atomic<bool> Stop{ false };
};
