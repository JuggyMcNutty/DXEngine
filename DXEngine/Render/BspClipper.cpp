
#include "Precomp.h"
#include "BspClipper.h"
#include "Lockstep.h"
#include "Math/bbox.h"
#include "Math/floating.h"
#include "Utils/StatClock.h"
#include <bit>
#include <climits>
#include <cmath>

#ifndef NOSSE
#include <immintrin.h>
#endif

// The pixel a screen coordinate falls in, held to 0..limit: clamped in
// float, so a coordinate far off the grid cannot overflow the cast, and
// truncated, which is the floor of one not below 0
int16_t BspClipper::PixelFloor(float v, int limit)
{
	return (int16_t)PixelClamp(v, (float)limit);
}

BspClipper::BspClipper()
{
}

BspClipper::~BspClipper()
{
}

void BspClipper::ClipperStats::Add(const ClipperStats& other)
{
	Transforms += other.Transforms;
	Points += other.Points;
	Clips += other.Clips;
	Rasters += other.Rasters;
	RasterAccepts += other.RasterAccepts;
	Boxes += other.Boxes;
	BoxBacks += other.BoxBacks;
	BoxIns += other.BoxIns;
	BoxOuts += other.BoxOuts;
	BoxHidden += other.BoxHidden;
	ClipTime += other.ClipTime;
	RasterTime += other.RasterTime;
	SpanTime += other.SpanTime;
	BoxTime += other.BoxTime;
}

void BspClipper::SetViewportSize(int width, int height)
{
	ViewportWidth = std::clamp(width, 1, (int)MaxWidth);
	ViewportHeight = std::clamp(height, 1, (int)MaxHeight);
}

ClipSpan* BspClipper::RowSpans(int y, size_t& count)
{
	if (y < Grid->Top || y >= Grid->Bottom)
	{
		static ClipSpan filled = { (int16_t)0x8000, (int16_t)0x7fff };
		count = 1;
		return &filled;
	}
	ClipRow& row = Grid->Rows[y];
	if (row.Count == ClipRow::Spilled)
	{
		count = Grid->Overflow[y].size();
		return Grid->Overflow[y].data();
	}
	count = row.Count;
	return row.Spans;
}

void BspClipper::RowInsert(int y, size_t pos, ClipSpan span)
{
	Grid->Free++;
	ClipRow& row = Grid->Rows[y];
	if (row.Count == ClipRow::Spilled)
	{
		Grid->Overflow[y].insert(Grid->Overflow[y].begin() + pos, span);
		return;
	}
	if (row.Count == ClipRow::InlineSpans)
	{
		Array<ClipSpan>& spilled = Grid->Overflow[y];
		spilled.assign(row.Spans, row.Spans + row.Count);
		spilled.insert(spilled.begin() + pos, span);
		row.Count = ClipRow::Spilled;
		return;
	}
	for (size_t i = row.Count; i > pos; i--)
		row.Spans[i] = row.Spans[i - 1];
	row.Spans[pos] = span;
	row.Count++;
}

void BspClipper::RowErase(int y, size_t pos)
{
	Grid->Free--;
	ClipRow& row = Grid->Rows[y];
	if (row.Count == ClipRow::Spilled)
	{
		Grid->Overflow[y].erase(Grid->Overflow[y].begin() + pos);
		return;
	}
	for (size_t i = pos + 1; i < row.Count; i++)
		row.Spans[i - 1] = row.Spans[i];
	row.Count--;
}

bool BspClipper::ChooseZone(int zone)
{
	zone &= MaxZones - 1;
	if (!(UsedZones & (1ull << zone)))
		return false;
	Grid = Zones[zone].get();
	return Grid->Free > 0;
}

void BspClipper::GiveSpans(int zone, const Array<PortalSpan>& spans)
{
	if (spans.empty())
		return;
	zone &= MaxZones - 1;
	std::unique_ptr<ZoneGrid>& grid = Zones[zone];
	if (!grid)
		grid = std::make_unique<ZoneGrid>();
	Grid = grid.get();
	if ((int)Grid->Rows.size() != ViewportHeight)
	{
		Grid->Rows.resize(ViewportHeight);
		Grid->Overflow.resize(ViewportHeight);
	}
	int top = INT_MAX, bottom = INT_MIN;
	for (const PortalSpan& span : spans)
	{
		top = std::min(top, (int)span.y);
		bottom = std::max(bottom, (int)span.y + 1);
	}
	if (!(UsedZones & (1ull << zone)))
	{
		UsedZones |= 1ull << zone;
		Grid->Free = 0;
		Grid->Top = Grid->Bottom = top;
	}
	// The rows not made so far, wholly filled
	auto fill = [&](int from, int to)
	{
		for (int y = from; y < to; y++)
		{
			Grid->Rows[y].Count = 1;
			Grid->Rows[y].Spans[0] = { (int16_t)0x8000, (int16_t)0x7fff };
		}
	};
	if (top < Grid->Top)
	{
		fill(top, Grid->Top);
		Grid->Top = top;
	}
	if (bottom > Grid->Bottom)
	{
		fill(Grid->Bottom, bottom);
		Grid->Bottom = bottom;
	}
	for (const PortalSpan& span : spans)
		FreeSpan(span.y, span.x0, span.x1);
}

// A row's pixels from x0 to x1 left to show again: what fills them cut away
void BspClipper::FreeSpan(int y, int16_t x0, int16_t x1)
{
	if (x0 >= x1)
		return;
	size_t count;
	ClipSpan* line = RowSpans(y, count);
	for (size_t pos = 0; pos < count && line[pos].x0 < x1;)
	{
		ClipSpan& span = line[pos];
		if (span.x1 <= x0)
		{
			pos++;
			continue;
		}
		bool left = span.x0 < x0, right = span.x1 > x1;
		if (left && right)
		{
			ClipSpan rest = { x1, span.x1 };
			span.x1 = x0;
			RowInsert(y, pos + 1, rest);
			return;
		}
		if (right)
		{
			span.x0 = x1;
			return;
		}
		if (left)
		{
			span.x1 = x0;
			pos++;
			continue;
		}
		RowErase(y, pos);
		line = RowSpans(y, count);
	}
}

void BspClipper::Setup(const mat4& world_to_projection, const Array<PortalSpan>& portalSpans, const vec4& portalPlane, int viewZone)
{
	WorldToProjection = world_to_projection;
	PortalPlane = portalPlane;

	viewZone &= MaxZones - 1;
	UsedZones = 1ull << viewZone;
	if (!Zones[viewZone])
		Zones[viewZone] = std::make_unique<ZoneGrid>();
	Grid = Zones[viewZone].get();
	if ((int)Grid->Rows.size() != ViewportHeight)
	{
		Grid->Rows.resize(ViewportHeight);
		Grid->Overflow.resize(ViewportHeight);
	}
	Grid->Top = 0;
	Grid->Bottom = Grid->Free = ViewportHeight;
	ClipSpan left = { (int16_t)0x8000, 0 };
	ClipSpan right = { (int16_t)ViewportWidth, (int16_t)0x7fff };
	for (ClipRow& row : Grid->Rows)
	{
		row.Count = 2;
		row.Spans[0] = left;
		row.Spans[1] = right;
	}
	
	if (!portalSpans.empty())
	{
		// Fill bsp clipper so only portal area is visible: each row's runs of
		// pixels no span of the portal holds, from left to right, row by row.
		// The spans, in whatever order they came, are marked on each row's
		// bits first: the gaps between them, as sorted by row and x0, which a
		// sky's thousands took a sort each frame for. A row's spans never
		// overlap, so the runs filled are the gaps the sorted spans leave.
		int width = ViewportWidth;
		int height = ViewportHeight;
		int words = (width + 63) / 64;
		PortalBits.assign((size_t)words * height, 0ull);
		for (const PortalSpan& span : portalSpans)
		{
			int x0 = std::max<int>(span.x0, 0);
			int x1 = std::min<int>(span.x1, width);
			if (span.y < 0 || span.y >= height || x0 >= x1)
				continue;
			uint64_t* row = PortalBits.data() + (size_t)span.y * words;
			for (int x = x0; x < x1;)
			{
				int bit = x & 63;
				int take = std::min(64 - bit, x1 - x);
				uint64_t mask = (take == 64 ? ~0ull : ((1ull << take) - 1)) << bit;
				row[x >> 6] |= mask;
				x += take;
			}
		}
		// The first pixel from x on whose bit is set (marked), or clear, else width
		auto nextBit = [&](const uint64_t* row, int x, bool marked)
		{
			while (x < width)
			{
				uint64_t bits = (marked ? row[x >> 6] : ~row[x >> 6]) >> (x & 63);
				if (bits)
					return std::min(x + std::countr_zero(bits), width);
				x = (x | 63) + 1;
			}
			return width;
		};
		for (int y = 0; y < height; y++)
		{
			const uint64_t* row = PortalBits.data() + (size_t)y * words;
			for (int x = 0; x < width;)
			{
				int marked = nextBit(row, x, true);
				if (marked > x)
					DrawSpan(y, x, marked, true);
				x = nextBit(row, marked, false);
			}
		}
	}
}

Array<PortalSpan> BspClipper::CheckPortal(const vec3* vertices, uint32_t count)
{
	VisibleSpans.clear();
	CollectSpans = true;
	CheckSurface(vertices, count, true);
	CollectSpans = false;
	return VisibleSpans;
}

void BspClipper::CheckPortal(const vec3* vertices, uint32_t count, Array<PortalSpan>& spans)
{
	Collected = &spans;
	CollectSpans = true;
	CheckSurface(vertices, count, true);
	CollectSpans = false;
	Collected = nullptr;
}

void BspClipper::CheckPortal(const PolygonRows& rows, uint32_t count, Array<PortalSpan>& spans)
{
	Collected = &spans;
	CollectSpans = true;
	CheckSurface(rows, count, true);
	CollectSpans = false;
	Collected = nullptr;
}

Array<PortalSpan> BspClipper::ProjectPortal(const vec3* vertices, uint32_t count)
{
	VisibleSpans.clear();
	CollectSpans = true;
	CollectOnly = true;
	CheckSurface(vertices, count, true);
	CollectOnly = false;
	CollectSpans = false;
	return VisibleSpans;
}

void BspClipper::ProjectPortal(const vec3* vertices, uint32_t count, Array<PortalSpan>& spans)
{
	CollectOnly = true;
	CheckPortal(vertices, count, spans);
	CollectOnly = false;
}

void BspClipper::ProjectPortal(const PolygonRows& rows, uint32_t count, Array<PortalSpan>& spans)
{
	CollectOnly = true;
	CheckPortal(rows, count, spans);
	CollectOnly = false;
}

bool BspClipper::CheckSurface(const vec3* vertices, uint32_t count, bool solid)
{
	if (count < 3)
		return false;

	numSurfs++;

	if (count <= MaxPolygonVertices)
		return DrawPolygon(vertices, count, solid);
	return DrawFan(vertices, count, solid);
}

bool BspClipper::DrawPolygon(const vec3* vertices, uint32_t count, bool solid)
{
	numTris += (int)count - 2;
	// STAT OCCLUSION's: transformed, as the original's ClipBspSurf counts a
	// surface and its points (Render.dll 0x10b14d05, 0x10b14f23); its clip,
	// projection and rows timed as the original's OccludeBsp clocks its
	// clip, raster and span stages (0x10b18038-0x10b1808f, 0x10b18110-
	// 0x10b181a5, 0x10b182c8-0x10b19914)
	StatClock clock(Stats.ClipTime, Timed);
	if (LocalEnds.size() < RowEnds())
		LocalEnds.resize(RowEnds());
	PolygonRows rows;
	ProjectPolygon(vertices, count, rows, LocalEnds.data(), &clock, &Stats);
	return TakeRows(rows, count, solid);
}

bool BspClipper::CheckSurface(const PolygonRows& rows, uint32_t count, bool solid)
{
	numSurfs++;
	numTris += (int)count - 2;
	return TakeRows(rows, count, solid);
}

bool BspClipper::TakeRows(const PolygonRows& rows, uint32_t count, bool solid)
{
	Stats.Transforms++;
	Stats.Points += (int)count;
	Stats.Clips += rows.Clips ? 1 : 0;
	Stats.Rasters += rows.Rasters ? 1 : 0;
	Stats.RasterAccepts += rows.RasterAccepts ? 1 : 0;
	LastSeen = false;
	if (!rows.RasterAccepts)
		return false;
	LastSeen = true;
	LastRect[0] = rows.Left;
	LastRect[1] = rows.TopY;
	LastRect[2] = rows.Right;
	LastRect[3] = rows.BottomY;

	// Each row given to the grid from the top, its ends read long after
	// they were stored: a conversion read back at once waits for its store
	// on the Xbox 360's in-order core
	bool result = false;
	const int32_t* ends = rows.Ends;
	if (int row = Lockstep::DrawnRow(); row >= rows.TopY && row < rows.BottomY)
	{
		const int32_t* end = ends + 2 * (row - rows.TopY);
		Lockstep::DrawnLine("row " + std::to_string(end[0]) + " to " + std::to_string(end[1]) + (solid ? " solid" : "") + ", free" + FreeText(row));
	}
	for (int y = rows.TopY; y < rows.BottomY; y++, ends += 2)
	{
		int16_t x0 = (int16_t)ends[0];
		int16_t x1 = (int16_t)ends[1];
		result |= DrawSpan((int16_t)y, x0, x1, solid);
	}
	return result;
}

void BspClipper::SetView(const vec3& eye, const mat4& worldToView, float tanX)
{
	Eye = eye;
	for (int i = 0; i < 3; i++)
		ViewAxes[i] = vec3(worldToView[i], worldToView[4 + i], worldToView[8 + i]);
	// The frame's figures as the original keeps them (Engine.dll
	// FSceneNode::ComputeRenderSize 0x10372980)
	float x = (float)ViewportWidth, y = (float)ViewportHeight;
	if (Lockstep::DrawnRow() >= 0)
	{
		char text[320];
		std::snprintf(text, sizeof(text), "view %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g", Eye.x, Eye.y, Eye.z,
			ViewAxes[0].x, ViewAxes[0].y, ViewAxes[0].z, ViewAxes[1].x, ViewAxes[1].y, ViewAxes[1].z, ViewAxes[2].x, ViewAxes[2].y, ViewAxes[2].z);
		Lockstep::DrawnLine(text);
	}
	MiddleX = (float)((x + 1.0001) * 0.5);
	MiddleY = (float)((y + 1.0001) * 0.5);
	Projection = x * 0.5f / tanX;
	float over = 1.0f / Projection;
	Slopes[0] = Slopes[1] = x * 0.5f * over;
	Slopes[2] = Slopes[3] = y * 0.5f * over;
}

void BspClipper::SetBounds(const ScreenBounds& bounds)
{
	if (!bounds.Set)
		return;
	float over = 1.0f / Projection;
	float halfX = (float)ViewportWidth * 0.5f, halfY = (float)ViewportHeight * 0.5f;
	Slopes[0] = (bounds.X0 - halfX) * -over;
	Slopes[1] = (bounds.X1 - halfX) * over;
	Slopes[2] = (bounds.Y0 - halfY) * -over;
	Slopes[3] = (bounds.Y1 - halfY) * over;
}

// A surface's polygon clipped by the view's sides and projected as the
// original's ClipBspSurf does it (Render.dll 0x10b14cb0), and its rows' ends
// as its raster setup steps them (0x10b19cc0): each edge from its upper end's
// row, its column in whole 65536ths of a pixel, the first row one step on.
// Two polygons' shared edge steps alike in both, so no pixel is left between
// them. Its sums are floats', as its x87 is held to 24 bits while it draws.
void BspClipper::ProjectPolygon(const vec3* vertices, uint32_t count, PolygonRows& rows, int32_t* ends, StatClock* clock, ClipperStats* stats) const
{
	rows = {};

	// Each side of the view passes through the eye, so there is no plane
	// before it to clip by. Each clip adds a point at most.
	vec3 bufferA[MaxPolygonVertices + 5];
	vec3 bufferB[MaxPolygonVertices + 5];
	float dist[MaxPolygonVertices + 5];
	vec3* in = bufferA;
	int n = (int)count;
	auto side = [&](const vec3& p, int k)
	{
		switch (k)
		{
		case 0: return p.z * Slopes[0] + p.x;
		case 1: return p.z * Slopes[1] - p.x;
		case 2: return p.z * Slopes[2] + p.y;
		default: return p.z * Slopes[3] - p.y;
		}
	};
	int outAny = 0, outAll = 15;
	for (int i = 0; i < n; i++)
	{
		vec3& v = in[i];
		v = ToView(vertices[i]);
		int out = 0;
		for (int k = 0; k < 4; k++)
			out |= std::signbit(side(v, k)) ? 1 << k : 0;
		outAny |= out;
		outAll &= out;
	}
	// Not wholly beyond one side, as the original's ClipBspSurf counts a
	// surface its points' outcodes do not reject together (0x10b14f7e)
	rows.Clips = outAll == 0;
	if (outAll != 0)
		return;

	// By each side some point is out of, then by a mirror's or a warp zone's
	// plane, the points' distances from it taken in the world
	bool portal = PortalPlane.x != 0.0f || PortalPlane.y != 0.0f || PortalPlane.z != 0.0f;
	for (int k = 0; k < 5; k++)
	{
		if (k < 4 ? !(outAny & (1 << k)) : !portal)
			continue;
		if (k == 4)
		{
			vec3 plane(dot(ViewAxes[0], PortalPlane.xyz()), dot(ViewAxes[1], PortalPlane.xyz()), dot(ViewAxes[2], PortalPlane.xyz()));
			float w = dot(Eye, PortalPlane.xyz()) + PortalPlane.w;
			for (int i = 0; i < n; i++)
				dist[i] = dot(in[i], plane) + w;
		}
		else
		{
			for (int i = 0; i < n; i++)
				dist[i] = side(in[i], k);
		}
		vec3* out = in == bufferA ? bufferB : bufferA;
		int m = 0;
		for (int i = 0, before = n - 1; i < n && m < MaxPolygonVertices + 4; before = i++)
		{
			if (!std::signbit(dist[before]))
				out[m++] = in[before];
			if (std::signbit(dist[before]) != std::signbit(dist[i]))
			{
				float t = dist[before] / (dist[before] - dist[i]);
				out[m++] = (in[i] - in[before]) * t + in[before];
			}
		}
		in = out;
		n = m;
		if (n < 3)
			return;
	}

	// Given to the rows, as the original counts each polygon its raster
	// setup is given (0x10b19e31, 0x10b19e7f)
	rows.Rasters = true;
	if (clock)
		clock->Next(stats->RasterTime);

	// On the frame, about a middle half a pixel and a shade on, and each
	// point's row, the nearest to half a pixel over it
	float sx[MaxPolygonVertices + 5];
	float sy[MaxPolygonVertices + 5];
	int row[MaxPolygonVertices + 5];
	int top = INT_MAX, bottom = INT_MIN;
	rows.Left = INT_MAX;
	rows.Right = INT_MIN;
	for (int i = 0; i < n; i++)
	{
		float over = Projection / in[i].z;
		sx[i] = in[i].x * over + MiddleX;
		sy[i] = in[i].y * over + MiddleY;
		row[i] = fistp(sy[i] - 0.5f);
		top = std::min(top, row[i]);
		bottom = std::max(bottom, row[i]);
		int column = fistp(sx[i] - 0.5f);
		rows.Left = std::min(rows.Left, column);
		rows.Right = std::max(rows.Right, column);
	}
	if (Lockstep::DrawnRow() >= 0)
	{
		std::string text = "points";
		char point[128];
		for (int i = 0; i < n; i++)
		{
			std::snprintf(point, sizeof(point), " %.9g,%.9g,%.9g:%.9g,%.9g", in[i].x, in[i].y, in[i].z, sx[i], sy[i]);
			text += point;
		}
		Lockstep::DrawnLine(text);
	}
	// Past the frame's top or bottom every point is taken at its own row,
	// held to the frame (0x10b19d95)
	if (top < 0 || bottom > ViewportHeight)
	{
		top = std::clamp(top, 0, ViewportHeight);
		bottom = std::clamp(bottom, 0, ViewportHeight);
		for (int i = 0; i < n; i++)
		{
			row[i] = std::clamp(row[i], 0, ViewportHeight);
			sy[i] = (float)row[i];
		}
	}
	if (top >= bottom)
		return;
	// Over a row of the grid: the original's accepted, whose rectangle its
	// spans show (0x10b19e7f)
	rows.RasterAccepts = true;
	rows.TopY = (int16_t)top;
	rows.BottomY = (int16_t)bottom;
	rows.Ends = ends;
	if (clock)
		clock->Next(stats->SpanTime);

	// The edges going up the frame end the rows on one side, those going
	// down on the other: which is the left the polygon's winding tells
	std::fill(ends, ends + 2 * (size_t)(bottom - top), 0);
	double area = 0.0;
	for (int i = 0, before = n - 1; i < n; before = i++)
	{
		area += (double)sx[before] * sy[i] - (double)sx[i] * sy[before];
		if (row[i] == row[before])
			continue;
		bool down = row[i] > row[before];
		int a = down ? before : i, b = down ? i : before;
		float step = (sx[b] - sx[a]) * 65536.0f / (sy[b] - sy[a]);
		uint32_t x = (uint32_t)fistp((((float)row[a] - sy[a]) * step + sx[a] * 65536.0f) - 0.5f);
		uint32_t dx = (uint32_t)fistp(step - 0.5f);
		int32_t* end = ends + 2 * (size_t)(row[a] - top) + (down ? 1 : 0);
		for (int y = row[a]; y < row[b]; y++, end += 2)
		{
			x += dx;
			*end = std::clamp((int32_t)x >> 16, 0, ViewportWidth);
		}
	}
	if (area < 0.0)
	{
		for (int32_t* end = ends, *last = ends + 2 * (size_t)(bottom - top); end < last; end += 2)
			std::swap(end[0], end[1]);
	}
}

bool BspClipper::DrawFan(const vec3* vertices, uint32_t count, bool solid)
{
	// STAT OCCLUSION's: transformed, its whole time the clip's
	StatClock clock(Stats.ClipTime, Timed);
	Stats.Transforms++;
	Stats.Points += (int)count;
	ShadedVertex buffer[3];
	ShadedVertex* triverts[3] = { &buffer[0], &buffer[1], &buffer[2] };

	bool result = false;
	triverts[0]->position = WorldToProjection * vec4(vertices[0], 1.0f);
	triverts[0]->clipDistance = dot(PortalPlane, vec4(vertices[0], 1.0f));
	triverts[1]->position = WorldToProjection * vec4(vertices[1], 1.0f);
	triverts[1]->clipDistance = dot(PortalPlane, vec4(vertices[1], 1.0f));
	for (uint32_t i = 2; i < count; i++)
	{
		triverts[2]->position = WorldToProjection * vec4(vertices[i], 1.0f);
		triverts[2]->clipDistance = dot(PortalPlane, vec4(vertices[i], 1.0f));
		result |= DrawTriangle(triverts, solid, false);
		std::swap(triverts[1], triverts[2]);
	}
	return result;
}

bool BspClipper::IsAABBVisible(const BBox& bbox, uint64_t zones)
{
	// STAT OCCLUSION's: tested and timed, as the original's BoundVisible
	// counts and clocks each box (Render.dll 0x10b1631e-0x10b17049)
	StatClock clock(Stats.BoxTime, Timed);
	return TestBox(ProjectBox(bbox), zones);
}

bool BspClipper::TestBox(const BoxRect& rect, uint64_t zones)
{
	Stats.Boxes++;
	switch (rect.Kind)
	{
	case BoxRect::Behind:
		// Wholly behind the eye
		// (0x10b16652)
		Stats.BoxBacks++;
		return false;
	case BoxRect::Outside:
		// Beyond a side, its box out of the view's pyramid (0x10b16e4f)
		Stats.BoxOuts++;
		return false;
	case BoxRect::EyeIn:
		// The eye in it or at it, the original's box the eye is in
		// (0x10b16542): the whole frame's rectangle
		Stats.BoxIns++;
		break;
	default:
		break;
	}

	for (uint64_t left = zones & UsedZones; left; left &= left - 1)
	{
		if (ChooseZone(std::countr_zero(left)) && BoxShows(rect))
			return true;
	}
	Stats.BoxHidden++;
	return false;
}

bool BspClipper::BoxShows(const BoxRect& rect)
{
	// A rectangle of no row, or whose every row the spans fill, is hidden,
	// as the original's spans hide a box (FSpanBuffer::BoxIsVisible
	// 0x10b21a20); one no pixel across shows where a span left holds it
	for (int y = std::max<int>(rect.TopY, Grid->Top); y < std::min<int>(rect.BottomY, Grid->Bottom); y++)
	{
		size_t count;
		const ClipSpan* line = RowSpans(y, count);
		for (size_t pos = 0; pos + 1 < count && line[pos].x1 < rect.X1; pos++)
		{
			if (line[pos].x1 < line[pos + 1].x0 && rect.X0 < line[pos + 1].x0)
				return true;
		}
	}
	return false;
}

// A box's rectangle as the original's URender::BoundVisible makes it (Render.dll
// 0x10b162e0): the whole frame with the eye in the box, none with it all
// behind the eye or all beyond one side; else its corners' projections, one
// behind the eye projected as it comes, each side some corner is beyond run to
// the frame's edge. Its sums are floats', in the original's order.
BspClipper::BoxRect BspClipper::ProjectBox(const BBox& bbox) const
{
	BoxRect rect;
	vec3 d[2] = { bbox.min - Eye, bbox.max - Eye };
	if (!(d[0].x > 0.0f) && !(d[1].x < 0.0f) && !(d[0].y > 0.0f) && !(d[1].y < 0.0f) && !(d[0].z > 0.0f) && !(d[1].z < 0.0f))
	{
		rect.Kind = BoxRect::EyeIn;
		rect.BottomY = (int16_t)ViewportHeight;
		rect.X1 = (int16_t)ViewportWidth;
		return rect;
	}

	// Each axis's share of each view axis, for the box's two ends
	vec3 share[3][2];
	for (int axis = 0; axis < 3; axis++)
	{
		for (int end = 0; end < 2; end++)
			share[axis][end] = vec3(d[end].x * ViewAxes[axis].x, d[end].y * ViewAxes[axis].y, d[end].z * ViewAxes[axis].z);
	}
	const vec3* ahead = share[2];
	if (!(ahead[0].x >= 0.0f || ahead[0].y >= 0.0f || ahead[0].z >= 0.0f || ahead[1].x >= 0.0f || ahead[1].y >= 0.0f || ahead[1].z >= 0.0f))
	{
		rect.Kind = BoxRect::Behind;
		return rect;
	}

	vec3 corners[8];
	int all = 15, any = 0;
	for (int i = 0; i < 8; i++)
	{
		auto along = [&](const vec3* ends)
		{
			float x = ends[i & 1].x, y = ends[(i >> 1) & 1].y, z = ends[i >> 2].z;
			return i < 4 ? (x + y) + z : i < 6 ? (x + z) + y : x + (y + z);
		};
		vec3& v = corners[i];
		v = vec3(along(share[0]), along(share[1]), along(share[2]));
		int out = 0;
		if (v.z * Slopes[0] + v.x < 0.0f) out |= 1;
		if (v.z * Slopes[1] - v.x < 0.0f) out |= 2;
		if (v.z * Slopes[2] + v.y < 0.0f) out |= 4;
		if (v.z * Slopes[3] - v.y < 0.0f) out |= 8;
		all &= out;
		any |= out;
	}
	if (all != 0)
	{
		rect.Kind = BoxRect::Outside;
		return rect;
	}

	float halfX = (float)ViewportWidth * 0.5f, halfY = (float)ViewportHeight * 0.5f;
	int left = INT_MAX, right = INT_MIN, top = INT_MAX, bottom = INT_MIN;
	// The last corner, the furthest along all three axes, never is: the
	// original's loop takes the first twice (0x10b16f02-0x10b16f87), so a box
	// whose edge on the frame is that corner's comes out short of it
	for (int i = 0; i < 7; i++)
	{
		const vec3& v = corners[i];
		float over = Projection / v.z;
		int x = fistp((over * v.x + halfX) - 0.5f);
		int y = fistp((over * v.y + halfY) - 0.5f);
		left = std::min(left, x);
		right = std::max(right, x);
		top = std::min(top, y);
		bottom = std::max(bottom, y);
	}
	if (any & 1) left = std::min(left, 0);
	if (any & 2) right = std::max(right, ViewportWidth);
	if (any & 4) top = std::min(top, 0);
	if (any & 8) bottom = std::max(bottom, ViewportHeight);

	rect.Kind = BoxRect::Rect;
	rect.X0 = (int16_t)std::clamp(left, 0, ViewportWidth);
	rect.X1 = (int16_t)std::clamp(right, 0, ViewportWidth);
	rect.TopY = (int16_t)std::clamp(top, 0, ViewportHeight);
	rect.BottomY = (int16_t)std::clamp(bottom, 0, ViewportHeight);
	return rect;
}

std::string BspClipper::FreeText(int y)
{
	std::string text;
	size_t count;
	const ClipSpan* line = RowSpans(y, count);
	for (size_t pos = 0; pos + 1 < count; pos++)
	{
		if (line[pos].x1 < line[pos + 1].x0)
			text += " " + std::to_string(line[pos].x1) + "-" + std::to_string(line[pos + 1].x0);
	}
	return text;
}

bool BspClipper::IsVisible(int16_t y, int16_t x0, int16_t x1)
{
	size_t count;
	const ClipSpan* line = RowSpans(y, count);
	for (size_t pos = 0; pos < count; pos++)
	{
		int16_t left = line[pos].x1;
		if (left >= x1)
			break;
		int16_t right = line[pos + 1].x0;

		left = std::max(left, x0);
		right = std::min(right, x1);
		if (left < right)
		{
			return true;
		}
	}
	return false;
}

bool BspClipper::DrawSpan(int16_t y, int16_t x0, int16_t x1, bool solid)
{
	if (x1 <= x0)
		return false;

	if (!solid)
		return IsVisible(y, x0, x1);

	numDrawSpans++;

	size_t count;
	ClipSpan* line = RowSpans(y, count);

	bool collect = CollectSpans;
	bool visible = false;
	size_t pos = 0;
	while (pos + 1 < count)
	{
		ClipSpan& span = line[pos];
		ClipSpan& nextspan = line[pos + 1];

		int16_t left = span.x1;
		if (left >= x1)
			break;
		int16_t right = nextspan.x0;

		left = std::max(left, x0);
		right = std::min(right, x1);
		if (left < right)
		{
			visible = true;

			if (collect)
			{
				PortalSpan portalSpan;
				portalSpan.x0 = left;
				portalSpan.x1 = right;
				portalSpan.y = y;
				(Collected ? *Collected : VisibleSpans).push_back(portalSpan);
				if (CollectOnly)
				{
					pos++;
					continue;
				}
			}

			if (left == span.x1)
			{
				span.x1 = right;
				if (span.x1 == nextspan.x0)
				{
					// The gap closed: the two spans are one, and the next gap
					// borders this span now, so it is looked at from here.
					// Moving on would pass it over unfilled.
					span.x1 = nextspan.x1;
					RowErase(y, pos + 1);
					line = RowSpans(y, count);
					continue;
				}
			}
			else if (right == nextspan.x0)
			{
				nextspan.x0 = left;
			}
			else
			{
				pos++;
				ClipSpan filled;
				filled.x0 = left;
				filled.x1 = right;
				RowInsert(y, pos, filled);
				line = RowSpans(y, count);
			}
		}
		pos++;
	}
	return visible;
}

bool BspClipper::DrawTriangle(const ShadedVertex* const* vert, bool solid, bool ccw)
{
	// Reject triangle if degenerate
	//if (IsDegenerate(vert))
	//	return false;

	numTris++;

	// Cull, clip and generate additional vertices as needed
	vec4 clippedvert[max_additional_vertices];
	int numclipvert = ClipEdge(vert);

	// Convert barycentric weights to actual vertices
	for (int i = 0; i < numclipvert; i++)
	{
		auto& v = clippedvert[i];
		v = vec4(0.0f);
		for (int w = 0; w < 3; w++)
		{
			float weight = weights[i * 3 + w];
			v.x += vert[w]->position.x * weight;
			v.y += vert[w]->position.y * weight;
			v.z += vert[w]->position.z * weight;
			v.w += vert[w]->position.w * weight;
		}
	}

	// Make viewport cover our spans
	float viewport_x = 0.0f;
	float viewport_y = 0.0f;
	float viewport_width = (float)ViewportWidth;
	float viewport_height = (float)ViewportHeight;

#ifdef NOSSE
	// Map to 2D viewport:
	for (int j = 0; j < numclipvert; j++)
	{
		auto& v = clippedvert[j];

		// Calculate normalized device coordinates:
		v.w = 1.0f / v.w;
		v.x *= v.w;
		v.y *= v.w;
		v.z *= v.w;

		// Apply viewport scale to get screen coordinates:
		v.x = viewport_x + viewport_width * (1.0f + v.x) * 0.5f;
		v.y = viewport_y + viewport_height * (1.0f + v.y) * 0.5f;
	}
#else
	// Map to 2D viewport:
	__m128 mviewport_x = _mm_set1_ps((float)viewport_x);
	__m128 mviewport_y = _mm_set1_ps((float)viewport_y);
	__m128 mviewport_halfwidth = _mm_set1_ps(viewport_width * 0.5f);
	__m128 mviewport_halfheight = _mm_set1_ps(viewport_height * 0.5f);
	__m128 mone = _mm_set1_ps(1.0f);
	int sse_length = (numclipvert + 3) / 4 * 4;
	for (int j = 0; j < sse_length; j += 4)
	{
		__m128 vx = _mm_loadu_ps(&clippedvert[j].x);
		__m128 vy = _mm_loadu_ps(&clippedvert[j + 1].x);
		__m128 vz = _mm_loadu_ps(&clippedvert[j + 2].x);
		__m128 vw = _mm_loadu_ps(&clippedvert[j + 3].x);
		_MM_TRANSPOSE4_PS(vx, vy, vz, vw);

		// Calculate normalized device coordinates:
		vw = _mm_div_ps(mone, vw);
		vx = _mm_mul_ps(vx, vw);
		vy = _mm_mul_ps(vy, vw);
		vz = _mm_mul_ps(vz, vw);

		// Apply viewport scale to get screen coordinates:
		vx = _mm_add_ps(mviewport_x, _mm_mul_ps(mviewport_halfwidth, _mm_add_ps(mone, vx)));
		vy = _mm_add_ps(mviewport_y, _mm_mul_ps(mviewport_halfheight, _mm_add_ps(mone, vy)));

		_MM_TRANSPOSE4_PS(vx, vy, vz, vw);
		_mm_storeu_ps(&clippedvert[j].x, vx);
		_mm_storeu_ps(&clippedvert[j + 1].x, vy);
		_mm_storeu_ps(&clippedvert[j + 2].x, vz);
		_mm_storeu_ps(&clippedvert[j + 3].x, vw);
	}
#endif

	/*if (twosided && numclipvert > 2)
	{
		ccw = !IsFrontfacing(clippedvert);
	}*/

	// Draw screen triangles
	bool result = false;
	if (ccw)
	{
		for (int i = numclipvert - 1; i > 1; i--)
		{
			vec4* args[3];
			args[0] = &clippedvert[numclipvert - 1];
			args[1] = &clippedvert[i - 1];
			args[2] = &clippedvert[i - 2];
			//if (IsFrontfacing(args))
			{
				result |= DrawClippedTriangle(args, solid);
			}
		}
	}
	else
	{
		for (int i = 2; i < numclipvert; i++)
		{
			vec4* args[3];
			args[0] = &clippedvert[0];
			args[1] = &clippedvert[i - 1];
			args[2] = &clippedvert[i];
			//if (IsFrontfacing(args))
			{
				result |= DrawClippedTriangle(args, solid);
			}
		}
	}
	return result;
}

int BspClipper::ClipEdge(const ShadedVertex* const* verts)
{
	bool DepthClamp = false;

	// use barycentric weights for clipped vertices
	weights = weightsbuffer;
	for (int i = 0; i < 3; i++)
	{
		weights[i * 3 + 0] = 0.0f;
		weights[i * 3 + 1] = 0.0f;
		weights[i * 3 + 2] = 0.0f;
		weights[i * 3 + i] = 1.0f;
	}

	// Clip and cull so that the following is true for all vertices:
	// -v.w <= v.x <= v.w
	// -v.w <= v.y <= v.w
	// -v.w <= v.z <= v.w

	// halfspace clip distances
	static const int numclipdistances = 6; // 9;
#ifdef NOSSE
	float clipdistance[numclipdistances * 3];
	bool needsclipping = false;
	float* clipd = clipdistance;
	for (int i = 0; i < 3; i++)
	{
		const auto& v = verts[i]->position;
		clipd[0] = v.x + v.w;
		clipd[1] = v.w - v.x;
		clipd[2] = v.y + v.w;
		clipd[3] = v.w - v.y;
		if (DepthClamp)
		{
			clipd[4] = 1.0f;
			//clipd[5] = 1.0f;
		}
		else
		{
			clipd[4] = v.z + v.w;
			//clipd[5] = v.w - v.z;
		}
		clipd[5] = verts[i]->clipDistance;
		//clipd[6] = v.gl_ClipDistance[0];
		//clipd[7] = v.gl_ClipDistance[1];
		//clipd[8] = v.gl_ClipDistance[2];
		// Any distance not at least zero (a NaN too) means clipping, as the SSE
		// path and DrawPolygon test it
		for (int j = 0; j < numclipdistances; j++)
			needsclipping = needsclipping || !(clipd[j] >= 0.0f);
		clipd += numclipdistances;
	}

	// If all halfspace clip distances are positive then the entire triangle is visible. Skip the expensive clipping step.
	if (!needsclipping)
	{
		return 3;
	}
#else
	__m128 mx = _mm_loadu_ps(&verts[0]->position.x);
	__m128 my = _mm_loadu_ps(&verts[1]->position.x);
	__m128 mz = _mm_loadu_ps(&verts[2]->position.x);
	__m128 mw = _mm_setzero_ps();
	_MM_TRANSPOSE4_PS(mx, my, mz, mw);
	__m128 clipd0 = _mm_add_ps(mx, mw);
	__m128 clipd1 = _mm_sub_ps(mw, mx);
	__m128 clipd2 = _mm_add_ps(my, mw);
	__m128 clipd3 = _mm_sub_ps(mw, my);
	__m128 clipd4 = DepthClamp ? _mm_set1_ps(1.0f) : _mm_add_ps(mz, mw);
	//__m128 clipd5 = DepthClamp ? _mm_set1_ps(1.0f) : _mm_sub_ps(mw, mz);
	__m128 clipd5 = _mm_setr_ps(verts[0]->clipDistance, verts[1]->clipDistance, verts[2]->clipDistance, 0.0f);
	//__m128 clipd6 = _mm_setr_ps(verts[0]->gl_ClipDistance[0], verts[1]->gl_ClipDistance[0], verts[2]->gl_ClipDistance[0], 0.0f);
	//__m128 clipd7 = _mm_setr_ps(verts[0]->gl_ClipDistance[1], verts[1]->gl_ClipDistance[1], verts[2]->gl_ClipDistance[1], 0.0f);
	//__m128 clipd8 = _mm_setr_ps(verts[0]->gl_ClipDistance[2], verts[1]->gl_ClipDistance[2], verts[2]->gl_ClipDistance[2], 0.0f);
	// Any distance not at least zero means clipping, a NaN too (not greater
	// or equal, which a NaN is not), as the plain path and DrawPolygon test
	// it: a less-than took a NaN as inside
	__m128 mneedsclipping = _mm_cmpnge_ps(clipd0, _mm_setzero_ps());
	mneedsclipping = _mm_or_ps(mneedsclipping, _mm_cmpnge_ps(clipd1, _mm_setzero_ps()));
	mneedsclipping = _mm_or_ps(mneedsclipping, _mm_cmpnge_ps(clipd2, _mm_setzero_ps()));
	mneedsclipping = _mm_or_ps(mneedsclipping, _mm_cmpnge_ps(clipd3, _mm_setzero_ps()));
	mneedsclipping = _mm_or_ps(mneedsclipping, _mm_cmpnge_ps(clipd4, _mm_setzero_ps()));
	mneedsclipping = _mm_or_ps(mneedsclipping, _mm_cmpnge_ps(clipd5, _mm_setzero_ps()));
	//mneedsclipping = _mm_or_ps(mneedsclipping, _mm_cmplt_ps(clipd6, _mm_setzero_ps()));
	//mneedsclipping = _mm_or_ps(mneedsclipping, _mm_cmplt_ps(clipd7, _mm_setzero_ps()));
	//mneedsclipping = _mm_or_ps(mneedsclipping, _mm_cmplt_ps(clipd8, _mm_setzero_ps()));
	if (_mm_movemask_ps(mneedsclipping) == 0)
	{
		return 3;
	}
	float clipdistance[numclipdistances * 4];
	_mm_storeu_ps(clipdistance, clipd0);
	_mm_storeu_ps(clipdistance + 4, clipd1);
	_mm_storeu_ps(clipdistance + 8, clipd2);
	_mm_storeu_ps(clipdistance + 12, clipd3);
	_mm_storeu_ps(clipdistance + 16, clipd4);
	_mm_storeu_ps(clipdistance + 20, clipd5);
	//_mm_storeu_ps(clipdistance + 24, clipd6);
	//_mm_storeu_ps(clipdistance + 28, clipd7);
	//_mm_storeu_ps(clipdistance + 32, clipd8);
#endif

	// Clip against each halfspace
	float* input = weights;
	float* output = weights + max_additional_vertices * 3;
	int inputverts = 3;
	for (int p = 0; p < numclipdistances; p++)
	{
		// Clip each edge
		int outputverts = 0;
		for (int i = 0; i < inputverts; i++)
		{
			int j = (i + 1) % inputverts;
#ifdef NOSSE
			float clipdistance1 =
				clipdistance[0 * numclipdistances + p] * input[i * 3 + 0] +
				clipdistance[1 * numclipdistances + p] * input[i * 3 + 1] +
				clipdistance[2 * numclipdistances + p] * input[i * 3 + 2];

			float clipdistance2 =
				clipdistance[0 * numclipdistances + p] * input[j * 3 + 0] +
				clipdistance[1 * numclipdistances + p] * input[j * 3 + 1] +
				clipdistance[2 * numclipdistances + p] * input[j * 3 + 2];
#else
			float clipdistance1 =
				clipdistance[0 + p * 4] * input[i * 3 + 0] +
				clipdistance[1 + p * 4] * input[i * 3 + 1] +
				clipdistance[2 + p * 4] * input[i * 3 + 2];

			float clipdistance2 =
				clipdistance[0 + p * 4] * input[j * 3 + 0] +
				clipdistance[1 + p * 4] * input[j * 3 + 1] +
				clipdistance[2 + p * 4] * input[j * 3 + 2];
#endif

			// Clip halfspace
			if ((clipdistance1 >= 0.0f || clipdistance2 >= 0.0f) && outputverts + 1 < max_additional_vertices)
			{
				float t1 = (clipdistance1 < 0.0f) ? std::max(-clipdistance1 / (clipdistance2 - clipdistance1), 0.0f) : 0.0f;
				float t2 = (clipdistance2 < 0.0f) ? std::min(1.0f + clipdistance2 / (clipdistance1 - clipdistance2), 1.0f) : 1.0f;

				// add t1 vertex
				for (int k = 0; k < 3; k++)
					output[outputverts * 3 + k] = input[i * 3 + k] * (1.0f - t1) + input[j * 3 + k] * t1;
				outputverts++;

				if (t2 != 1.0f && t2 > t1)
				{
					// add t2 vertex
					for (int k = 0; k < 3; k++)
						output[outputverts * 3 + k] = input[i * 3 + k] * (1.0f - t2) + input[j * 3 + k] * t2;
					outputverts++;
				}
			}
		}
		std::swap(input, output);
		inputverts = outputverts;
		if (inputverts == 0)
			break;
	}

	weights = input;
	return inputverts;
}

bool BspClipper::DrawClippedTriangle(const vec4* const* vertices, bool solid)
{
	// Sort vertices by Y position

	const vec4* sortedVertices[3];
	SortVertices(vertices, sortedVertices);

	int16_t clipright = ViewportWidth;
	int16_t clipbottom = ViewportHeight;

	// A pixel by its sample point, as DrawPolygon takes it
	float bias = 0.5f;
	int16_t topY = PixelFloor(sortedVertices[0]->y + bias, clipbottom);
	int16_t midY = PixelFloor(sortedVertices[1]->y + bias, clipbottom);
	int16_t bottomY = PixelFloor(sortedVertices[2]->y + bias, clipbottom);

	if (topY >= bottomY)
		return false;

	// Find start/end X positions for each line covered by the triangle:

	int16_t y = topY;

	float longDX = sortedVertices[2]->x - sortedVertices[0]->x;
	float longDY = sortedVertices[2]->y - sortedVertices[0]->y;
	float longStep = longDX / longDY;
	float longPos = sortedVertices[0]->x + longStep * (y + 0.5f - sortedVertices[0]->y) + bias;

	bool result = false;

	if (y < midY)
	{
		float shortDX = sortedVertices[1]->x - sortedVertices[0]->x;
		float shortDY = sortedVertices[1]->y - sortedVertices[0]->y;
		float shortStep = shortDX / shortDY;
		float shortPos = sortedVertices[0]->x + shortStep * (y + 0.5f - sortedVertices[0]->y) + bias;

		while (y < midY)
		{
			int16_t x0 = PixelFloor(shortPos, clipright);
			int16_t x1 = PixelFloor(longPos, clipright);
			if (x1 < x0) std::swap(x0, x1);

			result |= DrawSpan(y, x0, x1, solid);

			shortPos += shortStep;
			longPos += longStep;
			y++;
		}
	}

	if (y < bottomY)
	{
		float shortDX = sortedVertices[2]->x - sortedVertices[1]->x;
		float shortDY = sortedVertices[2]->y - sortedVertices[1]->y;
		float shortStep = shortDX / shortDY;
		float shortPos = sortedVertices[1]->x + shortStep * (y + 0.5f - sortedVertices[1]->y) + bias;

		while (y < bottomY)
		{
			int16_t x0 = PixelFloor(shortPos, clipright);
			int16_t x1 = PixelFloor(longPos, clipright);
			if (x1 < x0) std::swap(x0, x1);

			result |= DrawSpan(y, x0, x1, solid);

			shortPos += shortStep;
			longPos += longStep;
			y++;
		}
	}

	return result;
}

void BspClipper::SortVertices(const vec4* const* vertices, const vec4** sortedVertices)
{
	sortedVertices[0] = vertices[0];
	sortedVertices[1] = vertices[1];
	sortedVertices[2] = vertices[2];

	if (sortedVertices[1]->y < sortedVertices[0]->y)
		std::swap(sortedVertices[0], sortedVertices[1]);
	if (sortedVertices[2]->y < sortedVertices[0]->y)
		std::swap(sortedVertices[0], sortedVertices[2]);
	if (sortedVertices[2]->y < sortedVertices[1]->y)
		std::swap(sortedVertices[1], sortedVertices[2]);
}

bool BspClipper::IsDegenerate(const vec4* const* vert)
{
	// A degenerate triangle has a zero cross product for two of its sides.
	float ax = vert[1]->x - vert[0]->x;
	float ay = vert[1]->y - vert[0]->y;
	float az = vert[1]->w - vert[0]->w;
	float bx = vert[2]->x - vert[0]->x;
	float by = vert[2]->y - vert[0]->y;
	float bz = vert[2]->w - vert[0]->w;
	float crossx = ay * bz - az * by;
	float crossy = az * bx - ax * bz;
	float crossz = ax * by - ay * bx;
	float crosslengthsqr = crossx * crossx + crossy * crossy + crossz * crossz;
	return crosslengthsqr <= 1.e-8f;
}

bool BspClipper::IsFrontfacing(const vec4* const* vert)
{
	float a =
		vert[0]->x * vert[1]->y - vert[1]->x * vert[0]->y +
		vert[1]->x * vert[2]->y - vert[2]->x * vert[1]->y +
		vert[2]->x * vert[0]->y - vert[0]->x * vert[2]->y;
	return a <= 0.0f;
}
