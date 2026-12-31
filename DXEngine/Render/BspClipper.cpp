
#include "Precomp.h"
#include "BspClipper.h"
#include "Math/bbox.h"
#include "Utils/StatClock.h"
#include <bit>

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

// The rows made by the first Setup or SetViewportSize, at the frame's size:
// a portal's frame, made anew each time it is drawn, made its 4K grid's
// 2,160 rows first, then gave the most of them up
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
	if ((int)Rows.size() != ViewportHeight)
	{
		Rows.resize(ViewportHeight);
		Overflow.resize(ViewportHeight);
	}
}

ClipSpan* BspClipper::RowSpans(int y, size_t& count)
{
	ClipRow& row = Rows[y];
	if (row.Count == ClipRow::Spilled)
	{
		count = Overflow[y].size();
		return Overflow[y].data();
	}
	count = row.Count;
	return row.Spans;
}

void BspClipper::RowInsert(int y, size_t pos, ClipSpan span)
{
	ClipRow& row = Rows[y];
	if (row.Count == ClipRow::Spilled)
	{
		Overflow[y].insert(Overflow[y].begin() + pos, span);
		return;
	}
	if (row.Count == ClipRow::InlineSpans)
	{
		Array<ClipSpan>& spilled = Overflow[y];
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
	ClipRow& row = Rows[y];
	if (row.Count == ClipRow::Spilled)
	{
		Overflow[y].erase(Overflow[y].begin() + pos);
		return;
	}
	for (size_t i = pos + 1; i < row.Count; i++)
		row.Spans[i - 1] = row.Spans[i];
	row.Count--;
}

void BspClipper::Setup(const mat4& world_to_projection, const Array<PortalSpan>& portalSpans, const vec4& portalPlane)
{
	WorldToProjection = world_to_projection;
	FrustumClip = FrustumPlanes(world_to_projection);
	PortalPlane = portalPlane;

	if ((int)Rows.size() != ViewportHeight)
	{
		Rows.resize(ViewportHeight);
		Overflow.resize(ViewportHeight);
	}
	ClipSpan left = { (int16_t)0x8000, 0 };
	ClipSpan right = { (int16_t)ViewportWidth, (int16_t)0x7fff };
	for (ClipRow& row : Rows)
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
	ProjectPolygon(vertices, count, PixelSample, rows, LocalEnds.data(), &clock, &Stats);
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
	if (!rows.RasterAccepts)
		return false;

	// Each row given to the grid from the top, its ends read long after
	// they were stored: a conversion read back at once waits for its store
	// on the Xbox 360's in-order core
	bool result = false;
	const int32_t* ends = rows.Ends;
	for (int y = rows.TopY; y < rows.BottomY; y++, ends += 2)
	{
		int16_t x0 = (int16_t)ends[0];
		int16_t x1 = (int16_t)ends[1];
		if (x1 < x0) std::swap(x0, x1);
		result |= DrawSpan((int16_t)y, x0, x1, solid);
	}
	return result;
}

void BspClipper::ProjectPolygon(const vec3* vertices, uint32_t count, float pixelSample, PolygonRows& rows, int32_t* ends, StatClock* clock, ClipperStats* stats) const
{
	rows = {};

	// Each vertex in clip space with its distances to the six half-spaces
	// ClipEdge clips by: the view's four sides, the near plane and the
	// portal's plane. Each clip adds a vertex at most.
	struct ClipVertex
	{
		vec4 pos;
		float d[6];
	};
	ClipVertex bufferA[MaxPolygonVertices + 6];
	ClipVertex bufferB[MaxPolygonVertices + 6];
	ClipVertex* in = bufferA;
	int n = (int)count;
	bool needsClipping = false;
	int outAll = 0x3f;
	for (int i = 0; i < n; i++)
	{
		ClipVertex& v = in[i];
		v.pos = WorldToProjection * vec4(vertices[i], 1.0f);
		v.d[0] = v.pos.x + v.pos.w;
		v.d[1] = v.pos.w - v.pos.x;
		v.d[2] = v.pos.y + v.pos.w;
		v.d[3] = v.pos.w - v.pos.y;
		v.d[4] = v.pos.z + v.pos.w;
		v.d[5] = dot(PortalPlane, vec4(vertices[i], 1.0f));
		// Any distance not at least zero (a NaN too) means clipping; a
		// half-space every vertex is out of leaves none of the polygon
		int out = 0;
		for (int k = 0; k < 6; k++)
			out |= !(v.d[k] >= 0.0f) ? 1 << k : 0;
		needsClipping = needsClipping || out != 0;
		outAll &= out;
	}
	// Not wholly beyond one side, as the original's ClipBspSurf counts a
	// surface its points' outcodes do not reject together (0x10b14f7e)
	rows.Clips = outAll == 0;

	if (needsClipping)
	{
		for (int p = 0; p < 6; p++)
		{
			ClipVertex* out = in == bufferA ? bufferB : bufferA;
			int m = 0;
			for (int i = 0; i < n; i++)
			{
				const ClipVertex& a = in[i];
				const ClipVertex& b = in[i + 1 < n ? i + 1 : 0];
				bool aInside = a.d[p] >= 0.0f;
				bool bInside = b.d[p] >= 0.0f;
				if (aInside)
					out[m++] = a;
				if (aInside != bInside && m < MaxPolygonVertices + 6)
				{
					float t = a.d[p] / (a.d[p] - b.d[p]);
					ClipVertex& v = out[m++];
					v.pos = a.pos * (1.0f - t) + b.pos * t;
					for (int k = 0; k < 6; k++)
						v.d[k] = a.d[k] * (1.0f - t) + b.d[k] * t;
				}
				if (m >= MaxPolygonVertices + 6)
					break;
			}
			in = out;
			n = m;
			if (n < 3)
				return;
		}
	}

	if (n < 1)
		return;

	// Given to the rows, as the original counts each polygon its raster
	// setup is given (0x10b19e31, 0x10b19e7f)
	rows.Rasters = true;
	if (clock)
		clock->Next(stats->RasterTime);

	// To the viewport, as DrawTriangle maps a vertex: y runs down in clip
	// space here, and so do the grid's rows, the original's way up, its
	// roundings to a row's edge the original's too
	float halfWidth = (float)ViewportWidth * 0.5f;
	float halfHeight = (float)ViewportHeight * 0.5f;
	float sx[MaxPolygonVertices + 6];
	float sy[MaxPolygonVertices + 6];
	int top = 0;
	int bottom = 0;
	for (int i = 0; i < n; i++)
	{
		float invw = 1.0f / in[i].pos.w;
		sx[i] = 0.0f + halfWidth * (1.0f + in[i].pos.x * invw);
		sy[i] = 0.0f + halfHeight * (1.0f + in[i].pos.y * invw);
		if (sy[i] < sy[top])
			top = i;
		if (sy[i] > sy[bottom])
			bottom = i;
	}

	// A pixel is in when its sample point is (PixelSample): the rows whose
	// sample lines cross the polygon, each from where its edges cross that
	// line, the span floored, the right end left out.
	float bias = 1.0f - pixelSample;
	int16_t clipright = ViewportWidth;
	int16_t topY = PixelFloor(sy[top] + bias, ViewportHeight);
	int16_t bottomY = PixelFloor(sy[bottom] + bias, ViewportHeight);
	if (topY >= bottomY)
		return;
	// Over a row of the grid: the original's accepted, whose rectangle its
	// spans show (0x10b19e7f)
	rows.RasterAccepts = true;
	rows.TopY = topY;
	rows.BottomY = bottomY;
	rows.Ends = ends;

	// The two chains from the top vertex down, one each way round. An edge
	// takes the rows whose sample lines it crosses, its x stepped from where
	// it crosses its first one, as DrawClippedTriangle steps it.
	struct Chain
	{
		int vertex, dir, endRow;
		float pos, step;
	};
	auto startEdge = [&](Chain& c, int16_t row)
	{
		while (true)
		{
			int next = (c.vertex + c.dir + n) % n;
			c.endRow = PixelFloor(sy[next] + bias, ViewportHeight);
			if (row < c.endRow || next == bottom)
			{
				float dy = sy[next] - sy[c.vertex];
				c.step = dy != 0.0f ? (sx[next] - sx[c.vertex]) / dy : 0.0f;
				c.pos = sx[c.vertex] + c.step * (row + pixelSample - sy[c.vertex]) + bias;
				return;
			}
			c.vertex = next;
		}
	};
	Chain left = { top, 1, 0, 0.0f, 0.0f };
	Chain right = { top, -1, 0, 0.0f, 0.0f };
	startEdge(left, topY);
	startEdge(right, topY);
	if (clock)
		clock->Next(stats->SpanTime);

	// The rows' ends, each converted to an integer and stored, read back
	// only when the rows are given to the grid (TakeRows)
	float limit = (float)clipright;
	for (int16_t y = topY; y < bottomY; y++, ends += 2)
	{
		if (y >= left.endRow && left.vertex != bottom)
		{
			left.vertex = (left.vertex + left.dir + n) % n;
			startEdge(left, y);
		}
		if (y >= right.endRow && right.vertex != bottom)
		{
			right.vertex = (right.vertex + right.dir + n) % n;
			startEdge(right, y);
		}
		ends[0] = PixelClamp(left.pos, limit);
		ends[1] = PixelClamp(right.pos, limit);
		left.pos += left.step;
		right.pos += right.step;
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

bool BspClipper::IsAABBVisible(const BBox& bbox)
{
	// STAT OCCLUSION's: tested and timed, as the original's BoundVisible
	// counts and clocks each box (Render.dll 0x10b1631e-0x10b17049)
	StatClock clock(Stats.BoxTime, Timed);
	return TestBox(ProjectBox(bbox));
}

bool BspClipper::TestBox(const BoxRect& rect)
{
	Stats.Boxes++;
	switch (rect.Kind)
	{
	case BoxRect::Behind:
		// Wholly behind the near plane, the original's box behind the eye
		// (0x10b16652)
		Stats.BoxBacks++;
		return false;
	case BoxRect::Outside:
		// Beyond a side, its box out of the view's pyramid (0x10b16e4f)
		Stats.BoxOuts++;
		return false;
	case BoxRect::EyeIn:
		// The eye in it or at it, the original's box the eye is in
		// (0x10b16542)
		Stats.BoxIns++;
		return true;
	default:
		break;
	}

	// A rectangle of no pixel, or whose every row the spans fill, is
	// hidden, as the original's spans hide a box (0x10b1701c).
	if (rect.TopY < rect.BottomY && rect.X0 < rect.X1)
	{
		for (int y = rect.TopY; y < rect.BottomY; y++)
		{
			if (IsVisible(y, rect.X0, rect.X1))
				return true;
		}
	}
	Stats.BoxHidden++;
	return false;
}

BspClipper::BoxRect BspClipper::ProjectBox(const BBox& bbox) const
{
	BoxRect rect;

	// First quickly check if we can rule it out using the frustum planes
	int bits = FrustumClip.testIntersecting(bbox);
	if (bits == -1) // outside
	{
		rect.Kind = FrustumClip.outside(0, bbox) ? BoxRect::Behind : BoxRect::Outside;
		return rect;
	}

	if (bits & (1 << 0)) // Near plane intersecting with bbox
	{
		rect.Kind = BoxRect::EyeIn;
		return rect;
	}

	// Perform visibility check of the bounding box itself using the spans:

	// Vertices of the AABB
	vec4 verts[8] =
	{
		WorldToProjection * vec4(bbox.min.x, bbox.min.y, bbox.min.z, 1.0f),
		WorldToProjection * vec4(bbox.max.x, bbox.min.y, bbox.min.z, 1.0f),
		WorldToProjection * vec4(bbox.min.x, bbox.max.y, bbox.min.z, 1.0f),
		WorldToProjection * vec4(bbox.max.x, bbox.max.y, bbox.min.z, 1.0f),
		WorldToProjection * vec4(bbox.min.x, bbox.min.y, bbox.max.z, 1.0f),
		WorldToProjection * vec4(bbox.max.x, bbox.min.y, bbox.max.z, 1.0f),
		WorldToProjection * vec4(bbox.min.x, bbox.max.y, bbox.max.z, 1.0f),
		WorldToProjection * vec4(bbox.max.x, bbox.max.y, bbox.max.z, 1.0f)
	};

	float viewport_x = 0.0f;
	float viewport_y = 0.0f;
	float viewport_width = (float)ViewportWidth;
	float viewport_height = (float)ViewportHeight;

	// Map to 2D viewport:
	for (int j = 0; j < 8; j++)
	{
		auto& v = verts[j];

		// Calculate normalized device coordinates:
		v.w = 1.0f / v.w;
		v.x *= v.w;
		v.y *= v.w;
		v.z *= v.w;

		// Apply viewport scale to get screen coordinates:
		v.x = viewport_x + viewport_width * (1.0f + v.x) * 0.5f;
		v.y = viewport_y + viewport_height * (1.0f + v.y) * 0.5f;
	}

	// Find the 2D bounding box

	vec2 min2d = verts[0].xy();
	vec2 max2d = verts[0].xy();
	for (int j = 1; j < 8; j++)
	{
		min2d.x = std::min(min2d.x, verts[j].x);
		min2d.y = std::min(min2d.y, verts[j].y);
		max2d.x = std::max(max2d.x, verts[j].x);
		max2d.y = std::max(max2d.y, verts[j].y);
	}

	// if we are intersecting with any of the sides then include the entire edge
	if (bits & (1 << 2)) min2d.x = 0;
	if (bits & (1 << 3)) max2d.x = (float)ViewportWidth;
	if (bits & (1 << 4)) max2d.y = (float)ViewportHeight;
	if (bits & (1 << 5)) min2d.y = 0;

	// Check if any of it can be seen: each side the pixel it falls in, the
	// right and the bottom left out, as the original's BoundVisible makes a
	// box's rectangle (dx-reverse-info render-dll.md, which actors are
	// drawn), whatever a polygon's sample point.

	rect.Kind = BoxRect::Rect;
	rect.TopY = PixelFloor(min2d.y, ViewportHeight);
	rect.BottomY = PixelFloor(max2d.y, ViewportHeight);
	rect.X0 = PixelFloor(min2d.x, ViewportWidth);
	rect.X1 = PixelFloor(max2d.x, ViewportWidth);
	return rect;
}

std::string BspClipper::FreeSpans(int y)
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
	float bias = 1.0f - PixelSample;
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
	float longPos = sortedVertices[0]->x + longStep * (y + PixelSample - sortedVertices[0]->y) + bias;

	bool result = false;

	if (y < midY)
	{
		float shortDX = sortedVertices[1]->x - sortedVertices[0]->x;
		float shortDY = sortedVertices[1]->y - sortedVertices[0]->y;
		float shortStep = shortDX / shortDY;
		float shortPos = sortedVertices[0]->x + shortStep * (y + PixelSample - sortedVertices[0]->y) + bias;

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
		float shortPos = sortedVertices[1]->x + shortStep * (y + PixelSample - sortedVertices[1]->y) + bias;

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
