
#include "Precomp.h"
#include "UActor.h"
#include "VM/ScriptCall.h"
#include "Packages/Engine/Actors/Decoration/UDecoration.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Engine.h"

void UActor::TickSwimming(float elapsed)
{
	// Deus Ex's pawns swim as the original's do.
	if (UPawn* deusExPawn = UObject::TryCast<UPawn>(this))
		deusExPawn->DeusExPhysSwimming(elapsed);
}

// Deus Ex's swimming, the original's (Engine.dll; dx-reverse-info/
// engine-dll.md, moving: into the water, swimming), a whole frame in one
// move (TickPhysics). A player on a ladder climbs it instead (DeusExLadder).

namespace
{
	// The direction calcVelocity is given, as physWalking's (0x103d3d85-
	// 0x103d3dc5): the acceleration where each axis compares equal to 0,
	// else Core's SafeNormal of it, none under 1e-8 squared
	vec3 AccelDir(const vec3& acceleration)
	{
		return X87::Equal3(acceleration, vec3(0.0f)) ? acceleration : X87::SafeNormal(acceleration);
	}

	bool InWater(UZoneInfo* zone)
	{
		return zone && zone->bWaterZone();
	}
}

// APawn::physSwimming (0x103d3cd0).
// The step count is the fall's or walk's that handed over, one more for this
// step, and goes on to the fall it hands to, as the original's physSwimming
// (0x103d3cd0) counts: a tick's chain of falls and swims shares the fall's
// eight steps.
void UPawn::DeusExPhysSwimming(float deltaTime, int iterations)
{
	iterations++;
	if (DeusExLadder(deltaTime))
		return;
	UZoneInfo* zone = Region().Zone;
	if (!zone)
		return;

	// Its head out of the water, a pawn rising over 100 slows.
	if (!InWater(HeadRegion().Zone) && Velocity().z > 100.0f)
		Velocity().z *= 1.0f - deltaTime;

	OldLocation() = Location();
	bJustTeleported() = false;
	DeusExCalcVelocity(AccelDir(Acceleration()), deltaTime, WaterSpeed(), zone->ZoneFluidFriction(), true, false, true);
	float velZ = Velocity().z;

	// The zone's velocity for a player, and for another pawn in a zone moving
	// over 300; the move, by Swim, gives back the part of the tick it spent
	// out of the water.
	vec3 zoneVel(0.0f);
	if (UObject::TryCast<UPlayerPawn>(this) || dot(zone->ZoneVelocity(), zone->ZoneVelocity()) > 90000.0f)
		zoneVel = zone->ZoneVelocity() * 25.0f * deltaTime;
	vec3 adjusted = (Velocity() + zoneVel) * deltaTime;
	CollisionHit hit;
	float remaining = deltaTime * DeusExSwim(adjusted, hit);

	if (hit.Fraction < 1.0f)
	{
		vec3 gravDir(0.0f, 0.0f, zone->ZoneGravity().z > 0.0f ? 1.0f : -1.0f);
		vec3 desiredDir = X87::SafeNormal(adjusted);
		float upDown = dot(gravDir, X87::SafeNormal(Velocity()));
		if (std::abs(hit.Normal.z) < 0.2f && upDown < 0.5f && upDown > -0.2f)
		{
			// A wall met swimming level is stepped up, the step's rise kept
			// out of the velocity.
			float stepZ = Location().z;
			DeusExStepUp(gravDir, desiredDir, adjusted * (1.0f - hit.Fraction), hit);
			OldLocation().z = Location().z + (OldLocation().z - stepZ);
		}
		else
		{
			// Any other hit slides along it, a second wall through
			// TwoWallAdjust; each slide's Swim makes the time left over.
			ProcessHitWall(hit.Normal, hit.Actor);
			vec3 oldHitNormal = hit.Normal;
			vec3 delta;
			if (X87::Slide(adjusted, hit.Normal, hit.Fraction, delta, true))
			{
				float given = DeusExSwim(delta, hit);
				remaining = remaining * (1.0f - hit.Fraction) * given;
				if (hit.Fraction < 1.0f)
				{
					ProcessHitWall(hit.Normal, hit.Actor);
					TwoWallAdjust(desiredDir, delta, hit.Normal, oldHitNormal, hit.Fraction);
					given = DeusExSwim(delta, hit);
					remaining = remaining * (1.0f - hit.Fraction) * given;
				}
			}
		}
	}

	// The velocity is the distance over the time the move took, but for a Z
	// velocity something changed during it (Deus Ex's player stops when its
	// head goes under).
	if (!bJustTeleported() && remaining < deltaTime)
	{
		bool changedZ = velZ != Velocity().z;
		velZ = Velocity().z;
		Velocity() = X87::Per(Location() - OldLocation(), X87::Round((double)deltaTime - remaining));
		if (changedZ)
			Velocity().z = velZ;
	}

	// Out of the water it falls, and one swimming up out of it hops.
	if (!InWater(Region().Zone))
	{
		if (Physics() == PHYS_Swimming)
			SetPhysics(PHYS_Falling, nullptr);
		if (Velocity().z < 160.0f && Velocity().z > 0.0f)
			Velocity().z = (float)X87::Round(X87::Round(X87::Round(std::sqrt(X87::Round(X87::Round((double)Velocity().x * Velocity().x) + X87::Round((double)Velocity().y * Velocity().y)))) * 0.4) + 40.0);
	}

	if (remaining > 0.01f)
	{
		// The fall goes on with the chain's count
		if (Physics() == PHYS_Falling)
			TickFalling(remaining, iterations);
		else if (Physics() == PHYS_Flying)
			TickFlying(remaining);
	}
}

// APawn::startSwimming (0x103d2b70): a pawn whose move -- falling or walking
// -- took it into water, which its script made swim (ZoneChange), goes back
// to the water line between where the step began and where it is, the
// step's time for the way back given to the time left. Its velocity becomes
// the move's own doubled less the old (at most 4,000); one sinking slower
// than 160 sinks at 80 + 0.7 of its speed across, then it swims what is left.
void UPawn::DeusExStartSwimming(const vec3& oldVelocity, float timeTick, float remaining, int iterations)
{
	vec3 end = Location();
	FindWaterLine(OldLocation(), end);
	float waterTime = 0.0f;
	if (end != Location())
	{
		waterTime = timeTick * length(end - Location()) / length(Location() - OldLocation());
		remaining += waterTime;
		TryMoveHeldOff(end - Location());
	}
	// The move's time is all given back only for a pawn moved after its move
	// (the original would divide by 0); its velocity is kept then.
	if (!bBounce() && !bJustTeleported() && timeTick - waterTime > 0.0f)
	{
		vec3 velocity = X87::Per(Location() - OldLocation(), X87::Round((double)timeTick - waterTime)) * 2.0f - oldVelocity;
		if (dot(velocity, velocity) > 16000000.0f)
			velocity = X87::SafeNormal(velocity) * 4000.0f;
		Velocity() = velocity;
	}
	if (Velocity().z > -160.0f && Velocity().z < 0.0f)
		Velocity().z = -80.0f - length(Velocity().xy()) * 0.7f;
	if (remaining > 0.01f)
		DeusExPhysSwimming(remaining, iterations);
}

// APawn::Swim (0x103d3850): a move through the water; one that leaves it is
// brought back down to the water line, and the part of the move given back
// is returned. Both moves are handed the swim's hit, a move of nothing
// leaving it as it was, as a slide of nothing along a wall keeps the wall's.
float UPawn::DeusExSwim(const vec3& delta, CollisionHit& hit)
{
	vec3 start = Location();
	float given = 0.0f;
	TryMoveHeldOff(delta, hit);
	if (!InWater(Region().Zone))
	{
		vec3 end = Location();
		FindWaterLine(start, end);
		if (end != Location())
		{
			given = length(end - Location()) / length(delta);
			TryMoveHeldOff(end - Location(), hit);
		}
	}
	return given;
}

// APawn::stepUp (0x103ce4a0): up MaxStepHeight against gravity, the move,
// and down again. A player meeting a pushable decoration head on is slowed by
// its mass; a wall met far enough along is stepped up again; anything else is
// slid along, a second wall through TwoWallAdjust. Coming down on a floor
// steeper than 0.5 slides the rest of the way. Every move is handed the one
// hit, a move of nothing leaving it as it was: a walker head on into a wall
// slides nothing along it and meets the wall's hit again, HitWall a second
// time.
void UPawn::DeusExStepUp(const vec3& gravDir, const vec3& desiredDir, vec3 delta, CollisionHit& hit)
{
	vec3 down = gravDir * MaxStepHeight();
	TryMoveHeldOff(-down, hit);
	TryMoveHeldOff(delta, hit);
	if (hit.Fraction < 1.0f)
	{
		UDecoration* decoration = UObject::TryCast<UDecoration>(hit.Actor);
		if (UObject::TryCast<UPlayerPawn>(this) && decoration && decoration->bPushable() && dot(desiredDir, hit.Normal) < -0.9f)
		{
			bJustTeleported() = true;
			Velocity() = Velocity() * (Mass() / (decoration->Mass() + Mass()));
			ProcessHitWall(hit.Normal, hit.Actor);
			if (Physics() == PHYS_Falling)
				return;
		}
		else if (std::abs(hit.Normal.z) < 0.2f && dot(delta, delta) * hit.Fraction > 144.0f)
		{
			DeusExStepUp(gravDir, desiredDir, delta * (1.0f - hit.Fraction), hit);
			if (Physics() == PHYS_Falling)
				return;
		}
		else
		{
			ProcessHitWall(hit.Normal, hit.Actor);
			vec3 oldHitNormal = hit.Normal;
			vec3 slide;
			if (X87::Slide(delta, hit.Normal, hit.Fraction, slide, true))
			{
				TryMoveHeldOff(slide, hit);
				if (hit.Fraction < 1.0f)
				{
					ProcessHitWall(hit.Normal, hit.Actor);
					if (Physics() == PHYS_Falling)
						return;
					TwoWallAdjust(desiredDir, slide, hit.Normal, oldHitNormal, hit.Fraction);
					TryMoveHeldOff(slide, hit);
				}
			}
		}
	}
	TryMoveHeldOff(down, hit);
	if (hit.Fraction < 1.0f && hit.Normal.z < 0.5f)
	{
		vec3 slide;
		if (X87::Slide(down, hit.Normal, hit.Fraction, slide, true))
			TryMoveHeldOff(slide, hit);
	}
}
