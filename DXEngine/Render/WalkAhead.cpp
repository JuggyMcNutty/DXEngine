#include "Precomp.h"
#include "WalkAhead.h"
#include "VisibleFrame.h"
#include "RenderSubsystem.h"
#include "RenderDevice/Software/SoftwareWorkers.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Engine.h"
#include "Utils/Logger.h"
#include "Utils/Prefetch.h"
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

void WalkAhead::Begin(VisibleFrame* frame, bool kept)
{
	Active = false;
	Recording = false;
	This.clear();

	SoftwareWorkers* workers = engine->render->SceneWorkers();
	UModel* model = engine->Level->Model;
	if (!workers || workers->Begun() || !kept || frame->Clipper.Timed || AheadOff())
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
	LevelNodes = levelNodes;
	Mirror = frame->MirrorFlag;
	Sample = frame->Clipper.PixelSampleNow();
	if (++WalkID == 0)
		WalkID = 1;
	if (EntryCount != levelNodes)
	{
		Entries.reset(new NodeEntry[levelNodes]);
		EntryCount = levelNodes;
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
	int chunks = (int)((Last.size() + ChunkNodes - 1) / ChunkNodes);
	workers->Begin(chunks, [this](int chunk, int thread) { Work(chunk, thread); });
	Active = true;
}

void WalkAhead::Abandon()
{
	End();
	Recording = false;
	Last.clear();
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
		int visited = Last[i].Node;
		const BspNode& node = Nodes[visited];
		if (node.RenderBound != -1)
		{
			NodeEntry& entry = Entries[visited];
			entry.Box = clipper.ProjectBox(Model->Bounds[node.RenderBound]);
			entry.BoxReady.store(WalkID, std::memory_order_release);
		}
		if (!Last[i].Passed)
			continue;

		// The level's polygons on its plane the walk will give the clipper,
		// where its box passed then; the movers' filed ones left to the walk
		for (int poly = visited;;)
		{
			if ((size_t)poly < LevelNodes && Faces(Model, Model->Nodes[poly], Frame->ViewLocation))
			{
				const BspNode& polyNode = Model->Nodes[poly];
				NodeEntry& entry = Entries[poly];
				int count = polyNode.NumVertices;
				const BspVert* v = &Model->Vertices[polyNode.VertPool];
				for (int j = 0; j < count; j++)
					points[Mirror ? count - 1 - j : j] = Model->Points[v[j].Vertex];
				clipper.ProjectPolygon(points, (uint32_t)count, Sample, entry.Rows, scratch);
				bool ready = true;
				if (entry.Rows.RasterAccepts)
				{
					// Its ends where the walk reads them; none left, the walk
					// works the polygon out itself
					size_t need = 2 * (size_t)(entry.Rows.BottomY - entry.Rows.TopY);
					size_t at = EndsUsed.fetch_add(need, std::memory_order_relaxed);
					if (at + need <= EndsCapacity)
					{
						int32_t* ends = Ends.get() + at;
						std::memcpy(ends, scratch, need * sizeof(int32_t));
						entry.Rows.Ends = ends;
					}
					else
					{
						ready = false;
					}
				}
				if (ready)
					entry.PolyReady.store(WalkID, std::memory_order_release);
			}
			int next = Nodes[poly].Plane;
			if (next < 0)
				break;
			poly = next;
		}
	}
}

void WalkAhead::Fetch(int node, int nearer) const
{
	if ((size_t)node < EntryCount)
	{
		const char* walked = (const char*)&Nodes[node];
		const char* level = (const char*)&Model->Nodes[node];
		DXE_PREFETCH(walked);
		DXE_PREFETCH(walked + sizeof(BspNode) - 1);
		DXE_PREFETCH(level);
		DXE_PREFETCH(level + sizeof(BspNode) - 1);
		DXE_PREFETCH(&Entries[node]);
	}
	if ((size_t)nearer < EntryCount)
	{
		int surf = Model->Nodes[nearer].Surf;
		if (surf >= 0 && (size_t)surf < Model->Surfaces.size())
			DXE_PREFETCH(&Model->Surfaces[surf]);
	}
}

const BspClipper::BoxRect* WalkAhead::Box(int node) const
{
	if (!Active || (size_t)node >= EntryCount)
		return nullptr;
	const NodeEntry& entry = Entries[node];
	return entry.BoxReady.load(std::memory_order_acquire) == WalkID ? &entry.Box : nullptr;
}

const BspClipper::PolygonRows* WalkAhead::Polygon(int node) const
{
	if (!Active || (size_t)node >= EntryCount)
		return nullptr;
	const NodeEntry& entry = Entries[node];
	return entry.PolyReady.load(std::memory_order_acquire) == WalkID ? &entry.Rows : nullptr;
}
