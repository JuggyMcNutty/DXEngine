#pragma once

#include "Math/vec.h"
#include "Package/NameString.h"
#include <cstddef>

class UMesh;

// A mesh's pose as shares of its animation frames, each frame its first
// vertex's place among the mesh's: one or two while a sequence plays, one more
// for each tween broken off by another
struct MeshPose
{
	enum { MaxFrames = 8 };
	int Count = 0;
	int Offset[MaxFrames] = {};
	float Share[MaxFrames] = {};

	void Set(int offset0, int offset1, float t)
	{
		Count = 1;
		Offset[0] = offset0;
		Share[0] = 1.0f;
		if (t != 0.0f && offset1 != offset0)
			Toward(offset1, t);
	}

	// Moved that share of the way to another frame
	void Toward(int offset, float t)
	{
		int at = Count;
		for (int i = 0; i < Count; i++)
		{
			Share[i] *= 1.0f - t;
			if (Offset[i] == offset)
				at = i;
		}
		if (at == MaxFrames)
		{
			// Full: the least of them gives way, its share the new frame's
			at = 0;
			for (int i = 1; i < Count; i++)
				at = Share[i] < Share[at] ? i : at;
			Offset[at] = offset;
		}
		else if (at == Count)
		{
			Offset[Count] = offset;
			Share[Count++] = 0.0f;
		}
		Share[at] += t;
	}

	// A vertex's place, or its normal; false past the mesh's data
	template<typename T>
	bool At(const T& verts, size_t index, vec3& result) const
	{
		result = vec3(0.0f);
		for (int i = 0; i < Count; i++)
		{
			size_t v = index + Offset[i];
			if (v >= verts.size())
				return false;
			result += verts[v] * Share[i];
		}
		return true;
	}
};

// The pose an actor's mesh was last drawn in, and the tween it was in then
struct KeptPose
{
	MeshPose Pose;
	UMesh* Mesh = nullptr; // compared alone, never read through
	NameString Sequence;   // the last tween's
	float Frame = 0.0f;    // the AnimFrame it was last drawn at within one
	float Done = 1.0f;     // how much of it was gone then
};
