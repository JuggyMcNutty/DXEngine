#pragma once

#include "Packages/Engine/URenderIterator.h"

class UActor;

// One beam of LaserIterator's Beams[8]: the script's sBeam, laid out as the
// engine packs script structs: its bool, bActive, the first bit of a 32-bit
// word by its mask, 1, as DXParticle's (UParticleIterator.h), not a C
// bitfield's compiler-chosen bit.
struct DXBeam
{
	uint32_t flags;
	vec3 Location;
	Rotator Rotation;
	float Length;
	int NumSegments;

	bool Active() const { return (flags & 1u) != 0; }
};

// LaserEmitter's iterator: each beam drawn as a run of segments through one
// proxy actor; bRandomBeam is ElectricityEmitter's arcing
// (dx-reverse-info/deusex-dll.md, particles and lasers).
class ULaserIterator : public URenderIterator
{
public:
	using URenderIterator::URenderIterator;

	// Moves and turns the proxy onto the current item's stretch of its
	// beam; the last item draws again a segment kept on the way.
	UActor* CurrentItem() override;

	FixedArrayView<DXBeam, 8> Beams() { return FixedArray<DXBeam, 8>(PropOffsets_LaserIterator.Beams); }
	vec3& PrevLoc() { return Value<vec3>(PropOffsets_LaserIterator.prevloc); }
	vec3& PrevRand() { return Value<vec3>(PropOffsets_LaserIterator.prevRand); }
	vec3& SavedLoc() { return Value<vec3>(PropOffsets_LaserIterator.savedLoc); }
	Rotator& SavedRot() { return Value<Rotator>(PropOffsets_LaserIterator.SavedRot); }
	int& NextItem() { return Value<int>(PropOffsets_LaserIterator.NextItem); }
	UActor*& Proxy() { return Value<UActor*>(PropOffsets_LaserIterator.proxy); }
	BitfieldBool bRandomBeam() { return BoolValue(PropOffsets_LaserIterator.bRandomBeam); }

};
