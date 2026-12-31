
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

void UActor::TickFalling(float elapsed, int iterations)
{
	// Deus Ex's actors fall as the original's do.
	DeusExTickFalling(elapsed, iterations);
}

// AActor::physFalling (Engine.dll 0x103d0a50; dx-reverse-info/engine-dll.md,
// moving: falling), Deus Ex's. A pawn's air control first, then steps of the
// tick: each moves by the step's mean velocity, its move held off what it
// meets as ULevel::MoveActor holds it; a pawn the move takes into water swims
// on, a bounce gives HitWall, a floor (normal over 0.7) lands, a wall is slid
// along; the velocity after is the move's own, doubled less the old when it
// gained downward or the old was not falling, held to the zone's terminal
// velocity. It falls a whole frame (TickPhysics) in steps of at most 0.1 s,
// up to 8 counting the walk's or the swim's that hands it over, the walk
// after its landing counting on from its own (iterations), and stops
// where it lands, handing the landing the rest of the frame -- a floor met
// sliding along a wall none of it: a landing, a stop and a hand-over to
// swimming end the fall, the rest of the frame theirs. A player on a ladder climbs it instead
// (DeusExLadder). A step whose Z velocity turns over is split at the turn,
// as the original splits it.
void UActor::DeusExTickFalling(float deltaTime, int iterations)
{
	UPawn* pawn = UObject::TryCast<UPawn>(this);
	if (pawn && pawn->DeusExLadder(deltaTime))
		return;
	if (HasLeftWorld())
		return;

	UDecoration* decor = UObject::TryCast<UDecoration>(this);
	bool player = UObject::TryCast<UPlayerPawn>(this) != nullptr;

	// Each direction below is Core's SafeNormal, none under 1e-8 squared
	// (0x103d0c02, 0x103d0dc9, 0x103d1ad0, 0x103d2114, 0x103d2425)
	auto safeNormal = [](const vec3& v) { return X87::SafeNormal(v); };

	// A pawn's air control: AirControl, 0.05 when over 0.15 and a box its
	// size meets the world along its move this tick. The acceleration, made
	// level, is held to it x AccelRate -- more at a standstill, 1 at
	// GroundSpeed with no more air control than 0.05 -- or else the speed
	// across held where it is; it is put back after the tick.
	vec3 savedAcceleration = Acceleration();
	float maxAirSpeed = 0.0f;
	if (pawn)
	{
		// Its sums at the x87's precision: the speed across is compared
		// unstored (0x103d0d66, 0x103d0ea0), so a jump suggested at
		// GroundSpeed that comes to a shade under it speeds up in the air
		auto R = X87::Round;
		float airControl = pawn->AirControl();
		if (airControl > 0.15f)
		{
			float push = (float)R((double)airControl * pawn->AccelRate());
			vec3 dir = safeNormal(Acceleration());
			vec3 testWalk(
				(float)R((double)(float)R((double)(float)R((double)push * dir.x) + Velocity().x) * deltaTime),
				(float)R(R(R((double)push * dir.y) + Velocity().y) * deltaTime),
				0.0f);
			TraceFlags world;
			world.movers = true;
			world.world = true;
			CollisionHit hit = XLevel()->Collision.TraceFirstHit(Location(), Location() + testWalk, this, vec3(CollisionRadius(), CollisionRadius(), CollisionHeight()), world);
			if (hit.Actor)
				airControl = 0.05f;
		}
		float maxAccel = (float)R((double)airControl * pawn->AccelRate());
		Acceleration().z = 0.0f;
		double speed2d = R(std::sqrt(R(R((double)Velocity().y * Velocity().y) + R((double)Velocity().x * Velocity().x))));
		if (speed2d < 10.0)
			maxAccel = (float)R(R(R(10.0 - speed2d) / deltaTime) + maxAccel);
		else if (speed2d >= pawn->GroundSpeed())
		{
			if (airControl <= 0.05f)
				maxAccel = 1.0f;
			else
				maxAirSpeed = (float)speed2d;
		}
		if (X87::Under(R((double)maxAccel * maxAccel), X87::Dot(Acceleration(), Acceleration())))
			Acceleration() = safeNormal(Acceleration()) * maxAccel;
	}

	// One hit through every move of the fall, its steps' and their slides',
	// as the original's (0x103d0e38): a move of nothing leaves it as it was
	// (TryMoveHeldOff with a hit), so a slide of nothing along a wall meets
	// the wall's hit again.
	CollisionHit hit;
	float remaining = deltaTime;
	int bounces = 0;
	bool splitWeighed = false;
	while (remaining > 0.0f && iterations < 8)
	{
		iterations++;
		float tick = remaining > 0.1f ? std::min(0.1f, remaining * 0.5f) : remaining;
		remaining -= tick;
		OldLocation() = Location();
		bJustTeleported() = false;
		vec3 oldVelocity = Velocity();
		UZoneInfo* zone = Region().Zone;

		// The step's mean velocity: in water, buoyant and slowed by the
		// zone's fluid friction twice over; a bobbing decoration at half
		// gravity; a player falling with its feet in water slowed by their
		// zone's fluid friction; else gravity and the acceleration. Each
		// step of the sum is a float, in the original's order: halved, then
		// by the time. A ball falling back after a bounce so comes to 0, not
		// to 4 millionths under it, which its script takes for a stop.
		auto meanVelocity = [&](float step)
		{
			if (zone->bWaterZone())
			{
				double netGravity = 1.0 - Buoyancy() / (double)std::max(Mass(), 1.0f);
				double friction = (double)step * zone->ZoneFluidFriction();
				double kept = 1.0 - (friction + friction);
				vec3 gravity((float)(zone->ZoneGravity().x * netGravity), (float)(zone->ZoneGravity().y * netGravity), (float)(zone->ZoneGravity().z * netGravity));
				vec3 slowed((float)(oldVelocity.x * kept), (float)(oldVelocity.y * kept), (float)(oldVelocity.z * kept));
				Velocity() = (gravity + Acceleration()) * 0.5f * step + slowed;
			}
			else if (decor && decor->bBobbing())
			{
				Velocity() = (zone->ZoneGravity() * 0.5f + Acceleration()) * 0.5f * step + oldVelocity;
			}
			else if (player && pawn->FootRegion().Zone && pawn->FootRegion().Zone->bWaterZone() && oldVelocity.z < 0.0f)
			{
				double kept = 1.0 - (double)step * pawn->FootRegion().Zone->ZoneFluidFriction();
				vec3 slowed((float)(oldVelocity.x * kept), (float)(oldVelocity.y * kept), (float)(oldVelocity.z * kept));
				Velocity() = (zone->ZoneGravity() + Acceleration()) * 0.5f * step + slowed;
			}
			else
			{
				Velocity() = (zone->ZoneGravity() + Acceleration()) * 0.5f * step + oldVelocity;
			}
		};
		meanVelocity(tick);

		// A step whose Z velocity turns over, over 5 either way before and
		// after, is split at the turn when both parts are over 0.015 s, its
		// first part's mean taken again, the second part back to the time
		// left; the step after one weighed is not weighed (physFalling,
		// 0x103d0a50).
		if (!splitWeighed && (oldVelocity.z > 0.0f) != (Velocity().z > 0.0f) && std::abs(oldVelocity.z) > 5.0f && std::abs(Velocity().z) > 5.0f)
		{
			splitWeighed = true;
			double at = std::abs((double)oldVelocity.z) / (std::abs((double)Velocity().z) + std::abs((double)oldVelocity.z));
			double first = at * tick;
			double second = (1.0 - at) * tick;
			if (first > 0.015 && second > 0.015)
			{
				tick = (float)first;
				remaining = (float)(second + remaining);
				meanVelocity(tick);
			}
		}
		else
			splitWeighed = false;

		if (maxAirSpeed > 0.0f && dot(Velocity().xy(), Velocity().xy()) > maxAirSpeed * maxAirSpeed)
		{
			vec3 across = safeNormal(vec3(Velocity().x, Velocity().y, 0.0f)) * maxAirSpeed;
			Velocity().x = across.x;
			Velocity().y = across.y;
		}

		// The zone's velocity for any but a pawn, for a player, and for a
		// pawn in a zone moving over 200.
		vec3 zoneVel(0.0f);
		if (!pawn || player || dot(zone->ZoneVelocity(), zone->ZoneVelocity()) > 40000.0f)
			zoneVel = zone->ZoneVelocity();
		vec3 adjusted = (Velocity() + zoneVel) * tick;
		TryMoveHeldOff(adjusted, hit);
		if (bDeleteMe())
			return;

		// A pawn the move took into water, which its script made swim
		// (ZoneChange), swims the rest.
		if (pawn && Physics() == PHYS_Swimming)
		{
			remaining = (float)((1.0 - hit.Fraction) * tick + remaining);
			pawn->DeusExStartSwimming(oldVelocity, tick, remaining, iterations);
			return;
		}

		bool hitSomething = hit.Fraction < 1.0f;
		if (hitSomething)
		{
			// A decoration that hits the player loses a landing (not under 0).
			if (decor && UObject::TryCast<UPlayerPawn>(hit.Actor))
				decor->numLandings() = std::max(decor->numLandings() - 1, 0);

			if (bBounce())
			{
				// A bounce is HitWall's; the first two in the tick give the
				// rest of the step back.
				CallEvent(this, EventName::HitWall, { ExpressionValue::VectorValue(hit.Normal), ExpressionValue::ObjectValue(hit.Actor ? hit.Actor : Level()) });
				if (Physics() == PHYS_None)
					return;
				if (bounces < 2)
					remaining = (float)((1.0 - hit.Fraction) * tick + remaining);
				bounces++;
			}
			else if (hit.Normal.z > 0.7f)
			{
				// A floor: the velocity becomes the move's own, the distance
				// gone over the time it took, and the time the move did not
				// take is left to the landing.
				remaining = (float)((1.0 - hit.Fraction) * tick + remaining);
				if (!bJustTeleported() && hit.Fraction > 0.1f && hit.Fraction * tick > 0.003f)
					Velocity() = X87::Per(Location() - OldLocation(), (double)hit.Fraction * tick);
				PhysLanded(hit.Actor, hit.Normal, remaining, iterations);
				return;
			}
			else
			{
				// A wall: slid along, a second wall through TwoWallAdjust; a
				// floor the slide meets lands with the velocity as it is and
				// none of the tick left to walk (0x103d20b3, 0x103d220f), and
				// so does a ditch between two walls.
				ProcessHitWall(hit.Normal, hit.Actor);
				vec3 oldHitNormal = hit.Normal;
				vec3 delta;
				if (X87::Slide(adjusted, hit.Normal, hit.Fraction, delta, false))
				{
					TryMoveHeldOff(delta, hit);
					if (hit.Fraction < 1.0f)
					{
						if (hit.Normal.z > 0.7f)
						{
							PhysLanded(hit.Actor, hit.Normal, 0.0f, iterations);
							return;
						}
						ProcessHitWall(hit.Normal, hit.Actor);
						TwoWallAdjust(safeNormal(adjusted), delta, hit.Normal, oldHitNormal, hit.Fraction);
						bool ditch = oldHitNormal.z > 0.0f && hit.Normal.z > 0.0f && delta.z == 0.0f && dot(oldHitNormal, hit.Normal) < 0.0f;
						TryMoveHeldOff(delta, hit);
						if (ditch || hit.Normal.z > 0.7f)
						{
							PhysLanded(hit.Actor, hit.Normal, 0.0f, iterations);
							return;
						}
					}
				}
				vec3 slid = X87::Per(Location() - OldLocation(), tick);
				oldVelocity.x = slid.x;
				oldVelocity.y = slid.y;
			}
		}

		if ((!bBounce() || !hitSomething) && !bJustTeleported())
		{
			Velocity() = X87::Per(Location() - OldLocation(), tick) - zoneVel;
			if (Velocity().z < oldVelocity.z || oldVelocity.z >= 0.0f)
				Velocity() = Velocity() * 2.0f - oldVelocity;
			float terminal = Region().Zone->ZoneTerminalVelocity();
			if (dot(Velocity(), Velocity()) > terminal * terminal)
				Velocity() = safeNormal(Velocity()) * terminal;
		}
	}
	Acceleration() = savedAcceleration;
}
