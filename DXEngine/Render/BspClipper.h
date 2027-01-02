#pragma once

#include "Math/vec.h"
#include "Math/FrustumPlanes.h"
#include <algorithm>
#include <memory>

class BBox;
class StatClock;

class ClipSpan
{
public:
	int16_t x0;
	int16_t x1;
};

// A row's run of a portal's frame, the row under MaxHeight: eight bytes, where
// a 64-bit row made a sky's tens of thousands of them twice the memory to sort
// and copy
class PortalSpan
{
public:
	int32_t y;
	int16_t x0;
	int16_t x1;
};

// The rectangle of the frame a mirror or a sky shows in, over all its surfaces:
// each surface's own on the frame, whatever hides some of it
struct ScreenBounds
{
	float X0 = 0.0f, Y0 = 0.0f, X1 = 0.0f, Y1 = 0.0f;
	bool Set = false;
	void Add(const ScreenBounds& other)
	{
		if (!other.Set)
			return;
		if (!Set)
		{
			*this = other;
			return;
		}
		X0 = std::min(X0, other.X0);
		Y0 = std::min(Y0, other.Y0);
		X1 = std::max(X1, other.X1);
		Y1 = std::max(Y1, other.Y1);
	}
};

class BspClipper
{
public:
	BspClipper();
	~BspClipper();

	// The occlusion grid's size. Its cost is per row, so it follows the image
	// being drawn (VisibleFrame::Process) rather than a fixed 1080 rows, a
	// sample line for every image row and column, as the original's span
	// buffer is the frame's own: a frame scaled into a smaller grid culls a
	// surface or an actor shown only between two sample lines. Capped at
	// MaxWidth x MaxHeight, past any frame a device makes, the spans being
	// 16 bits; a grid starts at a 4K frame's size until it is set.
	void SetViewportSize(int width, int height);
	enum { MaxWidth = 16384, MaxHeight = 16384 };

	// The view's zone's spans the frame's, or its portal's; every other
	// zone's none
	void Setup(const mat4& world_to_projection, const Array<PortalSpan>& portalSpans, const vec4& portalPlane, int viewZone);

	// Each zone has a grid of its own, as the original's OccludeBsp keeps a
	// span buffer for each of the 64 (Render.dll 0x10b173d0): a surface and
	// an actor's proxy show through the spans of the zone they are seen in,
	// and a zone portal gives what shows of it to the zone beyond
	// (GiveSpans). What tests or fills the grid does the zone's chosen
	// last; false where nothing of that zone is left to show.
	enum { MaxZones = 64 };
	bool ChooseZone(int zone);
	// Spans given to a zone, a union with those it has (FSpanBuffer::MergeWith)
	void GiveSpans(int zone, const Array<PortalSpan>& spans);

	// The view a polygon is clipped and projected by (ProjectPolygon), after
	// the frame's size: where it is seen from, its axes, x across, y down and
	// z ahead, and its sides' slopes. The grid takes a surface's pixel by its
	// centre, a shade over (dx-reverse-info render-dll.md, a frame).
	void SetView(const vec3& eye, const mat4& worldToView, float tanX);
	// The view's sides drawn in to a mirror's or a sky's rectangle, as the
	// original's child frame has them (Render.dll CreateChildFrame
	// 0x10b15a40): what lies past it is out of the view, and a box across a
	// side of it runs to the frame's edge
	void SetBounds(const ScreenBounds& bounds);
	// The slopes of the left, right, top and bottom side
	const float* ViewSlopes() const { return Slopes; }
	// The rectangle of the polygon tested last
	ScreenBounds LastBounds() const
	{
		return LastSeen ? ScreenBounds{ (float)LastRect[0], (float)LastRect[1], (float)LastRect[2], (float)LastRect[3], true } : ScreenBounds();
	}
	// A point in the view's axes, and one of them in the world, in the
	// original's order; the view's pixels at a unit's depth
	vec3 ToView(const vec3& p) const
	{
		vec3 d = p - Eye;
		return vec3(
			(d.x * ViewAxes[0].x + d.y * ViewAxes[0].y) + d.z * ViewAxes[0].z,
			(d.x * ViewAxes[1].x + d.y * ViewAxes[1].y) + d.z * ViewAxes[1].z,
			(d.x * ViewAxes[2].x + d.y * ViewAxes[2].y) + d.z * ViewAxes[2].z);
	}
	vec3 ToWorld(const vec3& v) const { return Eye + (ViewAxes[0] * v.x + ViewAxes[1] * v.y + ViewAxes[2] * v.z); }
	float ViewProjection() const { return Projection; }

	bool CheckSurface(const vec3* vertices, uint32_t count, bool solid);

	// A polygon of MaxPolygonVertices points or fewer as the grid takes it,
	// worked out from the view alone -- clipped by the view's sides and its
	// portal's plane, projected, and each row's ends found
	// (ProjectPolygon), which reads only what the view's set-up wrote, so
	// that a worker can work it out ahead of the walk (WalkAhead) -- then its
	// rows filled in the walk's order (CheckSurface). What the projection
	// counts for STAT OCCLUSION comes with it.
	enum { MaxPolygonVertices = 64 };
	struct PolygonRows
	{
		bool Clips = false;         // its points' outcodes not rejecting it together
		bool Rasters = false;       // given to the rows
		bool RasterAccepts = false; // over a row of the grid
		int16_t TopY = 0;           // its rows, TopY up to BottomY
		int16_t BottomY = 0;
		int Left = 0, Right = 0;    // its points' columns, not held to the frame
		const int32_t* Ends = nullptr; // each row's two ends in turn
	};
	// ends: room for two a row of the frame (RowEnds); clock and stats the
	// walk's own, timing its stages, else none
	struct ClipperStats;
	void ProjectPolygon(const vec3* vertices, uint32_t count, PolygonRows& rows, int32_t* ends, StatClock* clock = nullptr, ClipperStats* stats = nullptr) const;
	size_t RowEnds() const { return (size_t)ViewportHeight * 2; }
	// The surface of count points as CheckSurface takes it, its rows worked
	// out ahead: counted and filled the same
	bool CheckSurface(const PolygonRows& rows, uint32_t count, bool solid);

	// A box's rectangle, each side the pixel it falls in, the right and the
	// bottom left out, as the original's BoundVisible makes it.
	bool IsAABBVisible(const BBox& bbox, uint64_t zones = ~0ull);

	// The rectangle worked out from the view alone (ProjectBox), as the
	// polygons' rows are, then tested against the grid (TestBox), counted
	// for STAT OCCLUSION as IsAABBVisible counts it
	struct BoxRect
	{
		enum Kinds : uint8_t { Behind, Outside, EyeIn, Rect };
		uint8_t Kind = Rect;
		int16_t TopY = 0;
		int16_t BottomY = 0;
		int16_t X0 = 0;
		int16_t X1 = 0;
	};
	BoxRect ProjectBox(const BBox& bbox) const;
	// Through any of the zones whose bits are set
	bool TestBox(const BoxRect& rect, uint64_t zones);

	// Whether any of the row's pixels from x0 to x1 shows through the spans,
	// with nothing filled or counted: the occlusion proxies' test, and a box's
	bool IsVisible(int16_t y, int16_t x0, int16_t x1);
	// What the spans leave free of a row, for the harness (Lockstep::DrawnLine)
	std::string FreeText(int y);

	Array<PortalSpan> CheckPortal(const vec3* vertices, uint32_t count);
	// The same spans appended to spans, the polygon's from its points or its
	// rows worked out ahead: no array of them made and copied for each
	void CheckPortal(const vec3* vertices, uint32_t count, Array<PortalSpan>& spans);
	void CheckPortal(const PolygonRows& rows, uint32_t count, Array<PortalSpan>& spans);

	// What of a polygon shows through the spans left, with nothing filled: a
	// mover's mirror the tracker does not file (VisibleFrame::
	// ProcessMoverMirrors), and a zone portal that hides nothing.
	Array<PortalSpan> ProjectPortal(const vec3* vertices, uint32_t count);
	void ProjectPortal(const vec3* vertices, uint32_t count, Array<PortalSpan>& spans);
	void ProjectPortal(const PolygonRows& rows, uint32_t count, Array<PortalSpan>& spans);

	int numDrawSpans;
	int numSurfs;
	int numTris;

	// STAT OCCLUSION's figures of a walk (VisibleFrame::Process), as the
	// original's ClipBspSurf, its raster setup and BoundVisible count them
	// (Render.dll 0x10b14d05-0x10b14f88, 0x10b19e31-0x10b19e88,
	// 0x10b1631e-0x10b17049): the polygons transformed and their points;
	// those not wholly beyond one side of the view; those given to the rows
	// and those of them over a row of the grid; the boxes tested, those
	// wholly behind the view, those the near plane cuts, those wholly beyond
	// a side of the view, and those the spans hide; and, while Timed, the
	// time clipping, projecting and stepping the rows, and testing the
	// boxes. An occlusion proxy's test counts none.
	struct ClipperStats
	{
		int Transforms = 0, Points = 0, Clips = 0, Rasters = 0, RasterAccepts = 0;
		int Boxes = 0, BoxBacks = 0, BoxIns = 0, BoxOuts = 0, BoxHidden = 0;
		double ClipTime = 0.0, RasterTime = 0.0, SpanTime = 0.0, BoxTime = 0.0;
		void Add(const ClipperStats& other);
	} Stats;
	bool Timed = false;

private:
	// A convex polygon clipped once and drawn a row at a time, one span to a
	// row, each edge stepped as DrawClippedTriangle steps it: a fan of
	// triangles drew as many spans to a row as it had triangles there, and
	// clipped each triangle on its own. One of more vertices goes by the fan.
	bool DrawPolygon(const vec3* vertices, uint32_t count, bool solid);
	bool DrawFan(const vec3* vertices, uint32_t count, bool solid);

	struct ShadedVertex
	{
		vec4 position;
		float clipDistance;
	};

	bool DrawTriangle(const ShadedVertex* const* vert, bool solid, bool ccw);
	int ClipEdge(const ShadedVertex* const* verts);

	bool DrawClippedTriangle(const vec4* const* vertices, bool solid);
	static int16_t PixelFloor(float v, int limit);
	// PixelFloor's pixel as an int32_t, for the caller to store
	static int32_t PixelClamp(float v, float limit)
	{
		v = v > 0.0f ? v : 0.0f; // a NaN too
		v = v < limit ? v : limit;
		return (int32_t)v;
	}
	bool DrawSpan(int16_t y, int16_t x0, int16_t x1, bool solid);
	// A projected polygon's rows filled and counted, as DrawPolygon's
	bool TakeRows(const PolygonRows& rows, uint32_t count, bool solid);
	// DrawPolygon's rows' ends, two a row of the frame
	Array<int32_t> LocalEnds;

	static bool IsDegenerate(const vec4* const* vert);
	static bool IsFrontfacing(const vec4* const* vert);
	static void SortVertices(const vec4* const* vertices, const vec4** sortedVertices);

	// A row of the grid, its spans in order with a sentinel at each end: in
	// a cache line of its own while they fit, else in Overflow[y]
	struct alignas(64) ClipRow
	{
		enum { InlineSpans = 15, Spilled = 0xffff };
		uint16_t Count = 0;
		ClipSpan Spans[InlineSpans];
	};
	ClipSpan* RowSpans(int y, size_t& count);
	void RowInsert(int y, size_t pos, ClipSpan span);
	void RowErase(int y, size_t pos);

	// A zone's grid: its rows from Top to Bottom made, any other wholly
	// filled; Free the runs left to show in all of them
	struct ZoneGrid
	{
		Array<ClipRow> Rows;
		Array<Array<ClipSpan>> Overflow;
		int Top = 0, Bottom = 0;
		int Free = 0;
	};
	bool BoxShows(const BoxRect& rect);
	void FreeSpan(int y, int16_t x0, int16_t x1);
	std::unique_ptr<ZoneGrid> Zones[MaxZones];
	uint64_t UsedZones = 0; // those given spans this frame
	ZoneGrid* Grid = nullptr;
	// LastBounds' as whole numbers: few who test a polygon ask for them
	int LastRect[4] = {};
	bool LastSeen = false;
	mat4 WorldToProjection;
	vec4 PortalPlane = vec4(0.0f);

	Array<PortalSpan> VisibleSpans;
	// Where the spans collected go, VisibleSpans if none
	Array<PortalSpan>* Collected = nullptr;
	// A portal's spans marked a bit a pixel, a row a run of words (Setup)
	Array<uint64_t> PortalBits;
	bool CollectSpans = false;
	bool CollectOnly = false;

	enum { max_additional_vertices = 16 };
	float weightsbuffer[max_additional_vertices * 3 * 2];
	float* weights = nullptr;

	int ViewportWidth = 4096;
	int ViewportHeight = 2160;
	vec3 Eye = vec3(0.0f);
	vec3 ViewAxes[3];
	float MiddleX = 0.0f, MiddleY = 0.0f, Projection = 1.0f, Slopes[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
};
