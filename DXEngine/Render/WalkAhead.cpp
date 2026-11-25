#include "Precomp.h"
#include "WalkAhead.h"
#include "VisibleFrame.h"
#include "RenderSubsystem.h"
#include "RenderDevice/Software/SoftwareWorkers.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Engine.h"
#include "Utils/Logger.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

WalkAhead::WalkAhead()
{
}

WalkAhead::~WalkAhead()
{
}

// DXE_WALK_AHEAD=0: every walk works its geometry out itself
static bool AheadOff()
{
	static const bool off = []
	{
		const char* value = std::getenv("DXE_WALK_AHEAD");
		return value && std::strcmp(value, "0") == 0;
	}();
	return off;
}

// A polygon the walk gives the clipper: of three points or more, a surface's,
// few enough for ProjectPolygon, facing the eye or two-sided or a portal, as
// VisibleFrame::ProcessNodeSurface takes it
bool WalkAhead::Faces(UModel* model, const BspNode& node, const vec4& eye)
{
	if (node.NumVertices < 3 || node.Surf < 0 || node.NumVertices > BspClipper::MaxPolygonVertices)
		return false;
	if (model->Surfaces[node.Surf].PolyFlags & (PF_TwoSided | PF_Portal))
		return true;
	vec4 plane = { node.PlaneX, node.PlaneY, node.PlaneZ, -node.PlaneW };
	return dot(eye, plane) >= 0.0f;
}

void WalkAhead::Begin(VisibleFrame* frame)
{
	Active = false;
	Recording = false;
	This.clear();

	SoftwareWorkers* workers = engine->render->SceneWorkers();
	UModel* model = engine->Level->Model;
	if (!workers || workers->Begun() || frame->PortalDepth != 0 || frame->Clipper.Timed || AheadOff())
	{
		Last.clear();
		return;
	}
	Recording = true;
	size_t levelNodes = model->Nodes.size();
	bool sameView = !Last.empty() && model == LastModel && levelNodes == LastNodeCount && frame->MirrorFlag == LastMirror;
	LastModel = model;
	LastNodeCount = levelNodes;
	LastMirror = frame->MirrorFlag;
	if (!sameView)
	{
		Last.clear();
		return;
	}

	Frame = frame;
	Model = model;
	Nodes = engine->Level->Collision.LineNodes().data();
	Mirror = frame->MirrorFlag;
	Sample = frame->Clipper.PixelSampleNow();
	if (++WalkID == 0)
		WalkID = 1;

	if (MapSize != levelNodes)
	{
		Map.reset(new NodeSlots[levelNodes]);
		MapSize = levelNodes;
	}
	size_t visits = Last.size();
	if (BoxCapacity < visits)
	{
		BoxCapacity = visits + visits / 2;
		Boxes.reset(new BoxSlot[BoxCapacity]);
	}
	PolyFirst.resize(visits);
	PolyCount.resize(visits);

	// Each visit a box slot, if its node has a box, and a slot for each
	// polygon its plane holds that the walk will give the clipper, where its
	// box passed: the level's own, the movers' filed ones left to the walk
	auto eachPolygon = [&](int node, auto&& take)
	{
		for (int poly = node;;)
		{
			if ((size_t)poly < levelNodes && Faces(model, model->Nodes[poly], frame->ViewLocation))
				take(poly);
			int next = Nodes[poly].Plane;
			if (next < 0)
				break;
			poly = next;
		}
	};
	size_t polys = 0;
	for (const Visit& visit : Last)
	{
		if (visit.Passed)
			eachPolygon(visit.Node, [&](int) { polys++; });
	}
	if (PolyCapacity < polys)
	{
		PolyCapacity = polys + polys / 2 + 64;
		Polys.reset(new PolySlot[PolyCapacity]);
	}
	int32_t slot = 0;
	for (size_t i = 0; i < visits; i++)
	{
		const Visit& visit = Last[i];
		NodeSlots& slots = Map[visit.Node];
		if (slots.Walk != WalkID)
			slots = { WalkID, -1, -1 };
		if (Nodes[visit.Node].RenderBound != -1)
			slots.Box = (int32_t)i;
		PolyFirst[i] = slot;
		if (visit.Passed)
		{
			eachPolygon(visit.Node, [&](int poly)
			{
				NodeSlots& polySlots = Map[poly];
				if (polySlots.Walk != WalkID)
					polySlots = { WalkID, -1, -1 };
				polySlots.Poly = slot;
				Polys[slot].Node = poly;
				slot++;
			});
		}
		PolyCount[i] = slot - PolyFirst[i];
	}

	// Room for the rows' ends the last walk's polygons took, and more
	size_t ends = std::max<size_t>(LastEndsUsed + LastEndsUsed / 2, 65536);
	if (EndsCapacity < ends)
	{
		EndsCapacity = ends;
		Ends.reset(new int32_t[EndsCapacity]);
	}
	EndsUsed.store(0, std::memory_order_relaxed);
	size_t scratch = frame->Clipper.RowEnds();
	if (Scratch.size() != (size_t)workers->Threads() || ScratchSize < scratch)
	{
		Scratch.clear();
		for (int i = 0; i < workers->Threads(); i++)
			Scratch.emplace_back(new int32_t[scratch]);
		ScratchSize = scratch;
	}

	Stop.store(false, std::memory_order_relaxed);
	int chunks = (int)((visits + ChunkNodes - 1) / ChunkNodes);
	workers->Begin(chunks, [this](int chunk, int thread) { Work(chunk, thread); });
	Active = true;
}

void WalkAhead::End()
{
	if (Active)
	{
		Active = false;
		// The nodes not begun yet are left: the walk is done with them
		Stop.store(true, std::memory_order_relaxed);
		try
		{
			engine->render->SceneWorkers()->End();
		}
		catch (const std::exception& e)
		{
			LogMessage(std::string("WalkAhead: ") + e.what());
		}
		catch (...)
		{
			LogMessage("WalkAhead: a worker's work threw");
		}
		LastEndsUsed = EndsUsed.load(std::memory_order_relaxed);
	}
	if (Recording)
		Last.swap(This);
	else
		Last.clear();
	This.clear();
	Recording = false;
}

void WalkAhead::Work(int chunk, int thread)
{
	size_t first = (size_t)chunk * ChunkNodes;
	size_t last = std::min(first + ChunkNodes, Last.size());
	int32_t* scratch = Scratch[thread].get();
	const BspClipper& clipper = Frame->Clipper;
	vec3 points[BspClipper::MaxPolygonVertices];
	for (size_t i = first; i < last; i++)
	{
		if (Stop.load(std::memory_order_relaxed))
			return;
		const BspNode& node = Nodes[Last[i].Node];
		if (node.RenderBound != -1)
		{
			BoxSlot& box = Boxes[i];
			box.Rect = clipper.ProjectBox(Model->Bounds[node.RenderBound]);
			box.Ready.store(WalkID, std::memory_order_release);
		}
		for (int32_t s = PolyFirst[i], end = s + PolyCount[i]; s < end; s++)
		{
			PolySlot& poly = Polys[s];
			const BspNode& polyNode = Model->Nodes[poly.Node];
			int count = polyNode.NumVertices;
			const BspVert* v = &Model->Vertices[polyNode.VertPool];
			for (int j = 0; j < count; j++)
				points[Mirror ? count - 1 - j : j] = Model->Points[v[j].Vertex];
			clipper.ProjectPolygon(points, (uint32_t)count, Sample, poly.Rows, scratch);
			if (poly.Rows.RasterAccepts)
			{
				// Its ends where the walk reads them; none left, the walk
				// works the polygon out itself
				size_t need = 2 * (size_t)(poly.Rows.BottomY - poly.Rows.TopY);
				size_t at = EndsUsed.fetch_add(need, std::memory_order_relaxed);
				if (at + need > EndsCapacity)
					continue;
				int32_t* ends = Ends.get() + at;
				std::memcpy(ends, scratch, need * sizeof(int32_t));
				poly.Rows.Ends = ends;
			}
			poly.Ready.store(WalkID, std::memory_order_release);
		}
	}
}

const BspClipper::BoxRect* WalkAhead::Box(int node) const
{
	if (!Active || (size_t)node >= MapSize)
		return nullptr;
	const NodeSlots& slots = Map[node];
	if (slots.Walk != WalkID || slots.Box < 0)
		return nullptr;
	const BoxSlot& box = Boxes[slots.Box];
	return box.Ready.load(std::memory_order_acquire) == WalkID ? &box.Rect : nullptr;
}

const BspClipper::PolygonRows* WalkAhead::Polygon(int node) const
{
	if (!Active || (size_t)node >= MapSize)
		return nullptr;
	const NodeSlots& slots = Map[node];
	if (slots.Walk != WalkID || slots.Poly < 0)
		return nullptr;
	const PolySlot& poly = Polys[slots.Poly];
	return poly.Ready.load(std::memory_order_acquire) == WalkID ? &poly.Rows : nullptr;
}
