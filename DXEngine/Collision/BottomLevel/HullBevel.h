#pragma once

#include "Math/floating.h"
#include "Math/vec.h"
#include <cmath>

// A hull's bevel along an axis, which the box checks try as another of its
// planes (Engine.dll 0x103f42f0, 0x103f19b0): of two planes whose normals
// point opposite ways along the axis while they turn the same way round it
// (their crosses with the axis dotted over a thousandth), through the line
// where they meet (FIntersectPlanes2, 0x103f6600), along the axis and facing
// as the first does. None where they are too nearly parallel to meet. Its
// sums at the x87's precision in the tick it runs in (X87), what the
// original keeps of each step a float.
inline bool HullBevel(const vec4& plane0, const vec4& plane1, int axis, vec4& bevel)
{
	auto R = X87::Round;
	const vec4& p = plane0;
	const vec4& q = plane1;
	auto two = [&](double a, double b, double c, double d) { return R(R(a * b) + R(c * d)); };
	auto less = [&](double a, double b, double c, double d) { return R(R(a * b) - R(c * d)); };
	double turn = axis == 0 ? two(p.y, q.y, p.z, q.z) : axis == 1 ? two(p.x, q.x, p.z, q.z) : two(p.x, q.x, p.y, q.y);
	if (!(turn > 0.001))
		return false;

	// FIntersectPlanes2, what it keeps of each step a float
	vec3 l((float)less(p.y, q.z, p.z, q.y), (float)less(p.z, q.x, q.z, p.x), (float)less(p.x, q.y, p.y, q.x));
	double length2 = R(two(l.x, l.x, l.y, l.y) + R((double)l.z * l.z));
	if (length2 < 0.000001)
		return false;
	float inv = (float)R(1.0 / length2);
	float y0 = (float)R((double)(float)less(l.z, p.x, l.x, p.z) * q.w);
	float x0 = (float)R((double)(float)less(l.y, p.z, l.z, p.y) * q.w);
	double z0 = R(less(p.y, l.x, l.y, p.x) * q.w);
	float y1 = (float)R((double)(float)less(l.x, q.z, l.z, q.x) * p.w);
	float x1 = (float)R((double)(float)less(l.z, q.y, l.y, q.z) * p.w);
	double z1 = R(less(l.y, q.x, l.x, q.y) * p.w);
	vec3 point(
		(float)R((double)(float)R((double)x1 + x0) * inv),
		(float)R((double)(float)R((double)y1 + y0) * inv),
		(float)R(R(z0 + z1) * inv));

	auto unit = [&](const vec3& v, double squared)
	{
		double scale = R(1.0 / R(std::sqrt(squared)));
		return vec3((float)R(v.x * scale), (float)R(v.y * scale), (float)R(v.z * scale));
	};
	l = unit(l, length2);

	vec3 normal = axis == 0 ? vec3(0.0f, -l.z, l.y) : axis == 1 ? vec3(l.z, 0.0f, -l.x) : vec3(-l.y, l.x, 0.0f);
	double nn = R(two(normal.x, normal.x, normal.y, normal.y) + R((double)normal.z * normal.z));
	if (!(nn > 0.0))
		return false;
	normal = unit(normal, nn);
	if (R(two(normal.z, p.z, normal.y, p.y) + R((double)normal.x * p.x)) < 0.0)
		normal = -normal;

	bevel = vec4(normal, (float)R(two(point.y, normal.y, point.z, normal.z) + R((double)point.x * normal.x)));
	return true;
}
