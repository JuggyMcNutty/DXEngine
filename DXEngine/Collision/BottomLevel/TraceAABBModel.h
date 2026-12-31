#pragma once

#include "HullBevel.h"
#include "Packages/Engine/Resources/Level/ULevel.h"

class TraceAABBModel
{
public:
	// The box check as Deus Ex's UModel::LineCheck makes it, for the backoff
	// its caller then takes off (Engine.dll 0x103f3c20): the box swept from
	// start to end, in floats, the hit where it touches, a hull entered up to
	// twice the trace's length counted, the level's hulls (not an
	// actorBrush's) bounded by their boxes as the original's are; the hit's
	// Fraction the walk's time of this trace, 0 for a start inside. A trace
	// of no length enters no hull, every plane running along it.
	// With objectToWorld, the model is an actor's brush placed in the world
	// by it: each plane is turned into the world, as the original's walk
	// turns its owner's by the owner's coordinates (Engine.dll 0x103f42f0),
	// and the box, the trace and the hits' normals are the world's.
	CollisionHitList Trace(UModel* model, const vec3& start, const vec3& end, const vec3& extents, bool actorBrush, const mat4* objectToWorld = nullptr);

private:
	dvec4 NodePlane(const BspNode* node) const;
	vec4 WalkPlane(const BspNode* node) const;
	void Walk(int iParent, int iNode, bool outside, CollisionHitList& hits);
	void TraceHull(BspNode* node, CollisionHitList& hits);

	// The segment of the trace a hull's planes, each pushed out by the box,
	// leave: the times, of the whole trace, the box enters and leaves. Its
	// sums are worked at the x87's precision in the tick it runs in (X87),
	// what the original stores of them floats (0x103f42f0's own for the
	// hull's planes and box faces, 0x103f5b80 for the bevels): 64 bits in a
	// level's tick, where a box standing against a wall and falling along it
	// meets it, 24 in the console's.
	struct SweepCursor
	{
		SweepCursor(const vec3& start, const vec3& end, const vec3& extents, float tend) : start(start), end(end), tend(tend), extents(extents)
		{
		}

		// A plane the box heads into raises the entry, one it heads out of
		// lowers the exit, and one it runs along with both ends' boxes
		// wholly in front of it misses the hull. A box whose middle lies on
		// or in front of the plane while the box reaches behind it, heading
		// in, enters at once (time 0); one whose middle is behind it entered
		// when its leading face crossed it, back along the trace, which
		// counts only when less than the trace's length back (the entry
		// starts at -1).
		bool ClipPlane(const vec4& plane)
		{
			auto R = X87::Round;
			float push = (float)R(R(R(std::abs((double)extents.x * plane.x)) + R(std::abs((double)extents.z * plane.z))) + R(std::abs((double)extents.y * plane.y)));
			auto distance = [&](const vec3& p) { return (float)R(R(R(R((double)p.z * plane.z) + R((double)p.y * plane.y)) + R((double)p.x * plane.x)) - plane.w); };
			float dist0 = distance(start);
			float dist1 = distance(end);

			double boxDist = R((double)dist0 - push);
			if (dist0 > dist1 && boxDist >= -push && boxDist < 0.0)
				boxDist = 0.0;

			// Along the plane within a hundred-thousandth, doubles in its
			// constants (Engine.dll 0x103f48c4)
			float across = (float)R((double)dist0 - dist1);

			if ((double)across >= -0.00001)
			{
				if ((double)across <= 0.00001)
				{
					if (dist0 > push && dist1 > push) // Line segment never hits our plane
					{
						nohit = true;
						return false;
					}
				}
				else if (R(boxDist / across) > tstart) // Plane normal is pointing towards our movement direction
				{
					tstart = (float)R(boxDist / across);
					hitnormal = plane.xyz();
				}
			}
			else if (R(boxDist / across) < tend) // Plane normal is pointing away from our movement direction
			{
				tend = (float)R(boxDist / across);
			}

			if (tstart < tend)
			{
				return true;
			}
			else
			{
				nohit = true;
				return false;
			}
		}

		// A bevel where the two planes' normals point opposite ways along the
		// axis while they turn the same way round it (their crosses with the
		// axis dotted over a thousandth, a double: Engine.dll 0x103f5273),
		// through the line where they meet (FIntersectPlanes2, 0x103f6600),
		// along the axis and facing as the first plane does. Planes too
		// nearly parallel to meet make none here.
		bool ClipBevel(const vec4& plane0, const vec4& plane1, int axis)
		{
			vec4 bevel;
			return !HullBevel(plane0, plane1, axis, bevel) || ClipPlane(bevel);
		}

		// The original's bounds of a level hull (FBoxCheck; dx-reverse-info
		// engine-dll.md, traces): its box a tenth of a unit bigger at both
		// ends in Z and toward -X and -Y, and as much smaller at +X and +Y.
		bool ClipOriginalBoxPlanes(const BBox& box)
		{
			vec4 boxPlanes[] =
			{
				{ 0.0f,  0.0f, -1.0f, (float)(0.1 - box.min.z)},
				{ 0.0f,  0.0f,  1.0f, (float)(box.max.z + 0.1)},
				{-1.0f,  0.0f,  0.0f, (float)(0.1 - box.min.x)},
				{ 1.0f,  0.0f,  0.0f, (float)(box.max.x - 0.1)},
				{ 0.0f, -1.0f,  0.0f, (float)(0.1 - box.min.y)},
				{ 0.0f,  1.0f,  0.0f, (float)(box.max.y - 0.1)}
			};

			for (int i = 0; i < 6; i++)
			{
				if (!ClipPlane(boxPlanes[i]))
					return false;
			}

			return true;
		}

		// Whether the box enters the hull, and when, of the whole trace: less
		// than nought if it starts inside, up to the exit the cursor began
		// with (twice the trace, or an earlier hull's hit).
		bool Hit(float& t) const
		{
			if (nohit || tstart <= -1.0f || tstart >= tend || tend <= 0.0f)
				return false;
			t = tstart;
			return true;
		}

		vec3 HitNormal() const
		{
			return hitnormal;
		}

	private:
		vec3 start;
		vec3 end;
		float tstart = -1.0f;
		float tend;
		vec3 extents;
		vec3 hitnormal = vec3(0.0f);
		bool nohit = false;
	};

	UModel* Model = nullptr;
	bool ActorBrush = false;

	// The trace in floats, as the original's check is given it: its start,
	// its end and the box's extent
	vec3 Start = vec3(0.0f);
	vec3 End = vec3(0.0f);
	vec3 Extents = vec3(0.0f);

	// The time of the nearest hit so far, of the whole trace, as the
	// original's walk keeps it in its result: a later hull counts only when
	// it is entered sooner, and none once a hull has the box inside at the
	// start
	float HitTime = 2.0f;

	// The placement's turn of a plane: its normal by the inverse transpose
	// of the linear part (one column each for X, Y and Z), its distance
	// moved by the translation
	bool Placed = false;
	dvec3 PlaneAxes[3];
	dvec3 Translation;
};
