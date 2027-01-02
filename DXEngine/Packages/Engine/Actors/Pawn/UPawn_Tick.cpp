
#include "Precomp.h"
#include "UPawn.h"
#include "VM/ScriptCall.h"
#include "VM/Frame.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Packages/Engine/Actors/Info/UZoneInfo.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Core/UClass.h"
#include "Utils/Logger.h"
#include "Engine.h"

// The pawn's latent moves and turns, polled where the original's
// ProcessState polls them (UActor::Tick); a Sleep or a FinishInterpolation
// as any actor's.
void UPawn::PollLatentAction(float elapsed)
{
	if (StateFrame->LatentState == LatentRunState::MoveTo)
	{
		if (DeusExPollMoveTo())
			StateFrame->LatentState = LatentRunState::Continue;
	}
	else if (StateFrame->LatentState == LatentRunState::MoveToward)
	{
		if (DeusExPollMoveToward())
			StateFrame->LatentState = LatentRunState::Continue;
	}
	else if (StateFrame->LatentState == LatentRunState::StrafeTo)
	{
		// The destination turned for the tick as MoveTo's is
		// (APawn::execPollStrafeTo 0x103bd7d0)
		vec3 dest = Destination();
		if (bAdvancedTactics() && Physics() == PHYS_Walking)
			CallEvent(this, "AlterDestination");
		TickRotateTo(Focus());
		if (DeusExMoveToward(Destination()))
			StateFrame->LatentState = LatentRunState::Continue;
		Destination() = dest;
	}
	else if (StateFrame->LatentState == LatentRunState::StrafeFacing)
	{
		if (FaceTarget())
		{
			Focus() = FaceTarget()->Location();
			vec3 oldDest = Destination();
			TickRotateTo(Focus());
			if (bAdvancedTactics() && Physics() == PHYS_Walking)
				CallEvent(this, "AlterDestination");
			if (DeusExMoveToward(Destination()))
				StateFrame->LatentState = LatentRunState::Continue;
			Destination() = oldDest;
		}
		else
		{
			StateFrame->LatentState = LatentRunState::Continue;
		}
	}
	else if (StateFrame->LatentState == LatentRunState::TurnTo)
	{
		GlideTurning();
		if (TickRotateTo(Focus()))
			StateFrame->LatentState = LatentRunState::Continue;
	}
	else if (StateFrame->LatentState == LatentRunState::TurnToward)
	{
		if (FaceTarget())
		{
			GlideTurning();
			Focus() = FaceTarget()->Location();
			if (TickRotateTo(Focus()))
				StateFrame->LatentState = LatentRunState::Continue;
		}
		else
		{
			StateFrame->LatentState = LatentRunState::Continue;
		}
	}
	else if (StateFrame->LatentState == LatentRunState::WaitForLanding)
	{
		if (Physics() != PHYS_Falling)
		{
			StateFrame->LatentState = LatentRunState::Continue;
		}
		else
		{
			// The original's poll (APawn::execPollWaitForLanding
			// 0x103bb730): the fall counted down from 2.5 s
			// (LatentFloat); past it, LongFall each tick.
			LatentFloat() -= elapsed;
			if (LatentFloat() < 0.0f)
				CallEvent(this, "LongFall");
		}
	}
	else
	{
		UActor::PollLatentAction(elapsed);
	}
}

void UPawn::Tick(float elapsed)
{
	// Deus Ex's tick starts as the original's AActor::Tick does: a pawn in
	// stasis, or waiting for its owner, does nothing more here.
	if (!StartTick())
		return;

	UActor::Tick(elapsed);

	if (bIsPlayer() && Role() >= ROLE_AutonomousProxy)
	{
		if (bViewTarget())
			CallEvent(this, EventName::UpdateEyeHeight, { ExpressionValue::FloatValue(elapsed) });
		else
			ViewRotation() = Rotation();
	}

	if (Weapon())
	{
		// The original's FarMoveActor (0x103a1aa0's end), its OldLocation
		// the new place too
		Weapon()->SetLocation(Location());
	}

	if (Role() == ROLE_Authority)
	{
		// The original's sight (AActor::Tick 0x103a1aa0): the counter runs
		// down from 0.2 s; while it is under 0 the pawn is due to look. A
		// player shows itself to every pawn due to look (APawn::ShowSelf
		// 0x103c0410), so SeePlayer is only ever sent a player; a pawn due
		// to look checks its enemy (APawn::CheckEnemyVisible 0x103c0280).
		if (SightCounter() < 0.0f)
			SightCounter() = (float)(SightCounter() + 0.2);
		SightCounter() -= elapsed;
		if (bIsPlayer() && !bHidden())
			ShowSelf();
		if (SightCounter() < 0.0f && IsEventEnabled(EventName::EnemyNotVisible))
		{
			CheckEnemyVisible();
			SightCounter() = 0.1f;
		}

		// Each due once under a thousandth of a second, set to 0 before its
		// event, as the original's (AActor::Tick 0x103a1aa0)
		if (PainTime() > 0.0f)
		{
			PainTime() -= elapsed;
			if (PainTime() < 0.001)
			{
				PainTime() = 0.0f;
				CallEvent(this, EventName::PainTimer);
			}
		}
		if (SpeechTime() > 0.0f)
		{
			SpeechTime() -= elapsed;
			if (SpeechTime() < 0.001)
			{
				SpeechTime() = 0.0f;
				CallEvent(this, EventName::SpeechTimer);
			}
		}
		if (bAdvancedTactics())
			CallEvent(this, EventName::UpdateTactics, { ExpressionValue::FloatValue(elapsed) });
	}
}

// Every other pawn due to look that sees this player (CanSee: the LOS flag
// set) is sent SeePlayer.
void UPawn::ShowSelf()
{
	// Timed for STAT GLOBAL's See, as the original's (Engine.dll 0x103c0456)
	StatClock clock(XLevel()->Stats.See);
	for (UPawn* other = Level()->PawnList(); other; other = other->nextPawn())
	{
		if (other != this && other->SightCounter() < 0.0f && other->IsEventEnabled(EventName::SeePlayer) && other->CanSee(this))
			CallEvent(other, EventName::SeePlayer, { ExpressionValue::ObjectValue(this) });
	}
}

// Its enemy seen (LineOfSightTo, which notes where each stood) is the time
// it was last seen; not seen, EnemyNotVisible.
void UPawn::CheckEnemyVisible()
{
	if (!Enemy())
		return;
	StatClock clock(XLevel()->Stats.See);
	if (LineOfSightTo(Enemy(), false))
		LastSeenTime() = Level()->TimeSeconds();
	else
		CallEvent(this, EventName::EnemyNotVisible);
}

void UPawn::TickRotating(float elapsed)
{
	if (Physics() == PHYS_Spider)
		return;

	// Only off the desired rotation, its numbers compared whole, or with a
	// roll in its rate, as the original's APawn::performPhysics calls it for
	// a pawn that is not a player (Engine.dll 0x103c9a70): at the desired
	// rotation its flags and any roll stay
	const Rotator& rotation = Rotation();
	const Rotator& desired = DesiredRotation();
	if (rotation.Pitch != desired.Pitch || rotation.Yaw != desired.Yaw || rotation.Roll != desired.Roll || RotationRate().Roll > 0)
		DeusExPhysicsRotation(elapsed);
}

// APawn::physicsRotation (Engine.dll 0x103c9f30; dx-reverse-info/
// engine-dll.md, moving: turning), Deus Ex's for a pawn that is not a
// player: it rotates to DesiredRotation, its yaw the shortest way at
// RotationRate's yaw a second; its pitch, when it is not the desired one,
// the shortest way at half a turn a second, toward 0 walking or falling and
// the desired pitch otherwise, then held within RotationRate's pitch of
// level; its roll 0. A player's: UPlayerPawn::TickRotating. No
// EndedRotation.
void UPawn::DeusExPhysicsRotation(float deltaTime)
{
	bRotateToDesired() = true;
	bFixedRotationDir() = false;

	int yaw = Rotation().Yaw;
	int pitch = Rotation().Pitch;
	if (DesiredRotation().Yaw != yaw)
		yaw = Rotator::TurnToShortest(yaw, DesiredRotation().Yaw, (int)std::abs(X87::Round((double)RotationRate().Yaw * deltaTime)));
	if (DesiredRotation().Pitch != pitch)
	{
		int target = (Physics() == PHYS_Walking || Physics() == PHYS_Falling) ? 0 : DesiredRotation().Pitch;
		pitch = Rotator::TurnToShortest(pitch, target, (int)X87::Round((double)deltaTime * 32768.0));
		int limit = RotationRate().Pitch;
		if (pitch >= 0x8000)
		{
			if (pitch < 0x10000 - limit)
				pitch = 0x10000 - limit;
		}
		else if (pitch > limit)
		{
			pitch = limit;
		}
	}
	if (pitch != Rotation().Pitch || yaw != Rotation().Yaw || Rotation().Roll != 0)
		SetRotation(Rotator(pitch, yaw, 0));
}

bool UPawn::TickRotateTo(const vec3& target)
{
	if (Physics() == PHYS_Spider)
		return true;

	// The original's (APawn::rotateToward, Engine.dll 0x103be980): the yaw
	// kept within a turn, 0 to 65535, which a script reads
	DesiredRotation() = Rotator::FromVector(target - Location());
	DesiredRotation().Yaw &= 0xffff;

	if (Physics() == PHYS_Walking && (!MoveTarget() || !MoveTarget()->IsA("Pawn")))
	{
		DesiredRotation().Pitch = 0;
	}

	int off = std::abs(DesiredRotation().Yaw - (Rotation().Yaw & 0xffff));
	return off < 2000 || off > 0xffff - 2000;
}

// A pawn that glides and cannot strafe, a bird or a fish, goes on the way it
// faces while it turns, as the original's TurnTo and TurnToward have it at
// their start and each tick (Engine.dll 0x103bdec0, 0x103be020)
void UPawn::GlideTurning()
{
	if (bCanGlide() && !bCanStrafe() && (Physics() == PHYS_Flying || Physics() == PHYS_Swimming))
		Acceleration() = Coords::Rotation(Rotation()).XAxis * AccelRate();
}

// The original's APawn::moveToward (dx-reverse-info/engine-dll.md, moving):
// one tick of a move toward dest -- the acceleration set toward it at the
// full rate --, and whether it is reached: within 16 units across (and the
// pawn's height, at least 48, up or down), or the move's time out, or for a
// pawn to move to within reach of it. Near the spot it slows. DXEngine's own
// took a spot reached within a fifth of the speed across, 20 units or more
// at a walk, outside a pawn's cylinder -- so ScriptedPawn's CheckDestLoc
// counted each leg of a patrol a miss and backed the pawn off at the fourth.
bool UPawn::DeusExMoveToward(const vec3& dest)
{
	vec3 dir = dest - Location();
	if (Physics() == PHYS_Walking)
	{
		dir.z = 0.0f;
	}
	else if (Physics() == PHYS_Falling)
	{
		// Falling, it steers only where gravity is well under its zone's
		// default, and arrives once well under the spot.
		UZoneInfo* zone = Region().Zone;
		UZoneInfo* defaultZone = zone ? zone->Class->GetDefaultObject<UZoneInfo>() : nullptr;
		if (!zone || !defaultZone || defaultZone->ZoneGravity().z * 0.9f >= zone->ZoneGravity().z)
			return false;
		dir.z = 0.0f;
		Acceleration() = X87::SafeNormal(dir) * AccelRate();
		if (Velocity().z >= 0.0f)
			return false;
		return Location().z + 100.0f < dest.z;
	}

	// An item it has come up to it touches.
	UActor* target = MoveTarget();
	if (target && UObject::TryCast<UInventory>(target))
	{
		vec3 offset = Location() - target->Location();
		if (std::abs(offset.z) < CollisionHeight() && offset.x * offset.x + offset.y * offset.y < CollisionRadius() * CollisionRadius())
			CallEvent(target, EventName::Touch, { ExpressionValue::ObjectValue(this) });
	}

	// The sums from here the x87's (X87), what the original keeps of them
	// floats
	auto R = X87::Round;
	float dist = X87::Length(dir);
	bool glider = bCanGlide() && !bCanStrafe() && (Physics() == PHYS_Flying || Physics() == PHYS_Swimming);

	if (dir.x * dir.x + dir.y * dir.y < 256.0f && std::abs(dir.z) < std::max(CollisionHeight(), 48.0f))
	{
		if (!glider)
			Acceleration() = vec3(0.0f);
		return true;
	}

	// A glider goes the way it faces; the rest straight at the spot.
	if (glider)
		dir = Coords::Rotation(Rotation()).XAxis;
	else if (dist > 0.0f)
	{
		float over = (float)R(1.0 / dist);
		dir = vec3(dir.x * over, dir.y * over, (float)R(R(1.0 / dist) * dir.z));
	}
	Acceleration() = dir * AccelRate();

	if (MoveTimer() < 0.0f)
		return true;
	if (target && UObject::TryCast<UPawn>(target))
		return R(R((double)target->CollisionRadius() + CollisionRadius()) + R(MeleeRange() * 0.8)) > dist;

	// Moving fast, it steers its velocity onto the spot's line.
	float speed = X87::Length(Velocity());
	if (!glider && speed > 100.0f)
	{
		double over = R(1.0 / speed);
		float velX = (float)R(over * Velocity().x), velY = (float)R(over * Velocity().y);
		double velZ = R(over * Velocity().z);
		double along = R(R(R(velZ * dir.z) + R((double)velY * dir.y)) + R((double)velX * dir.x));
		double turn = R(R(R(1.0 - along) * speed) * 0.2);
		float offX = velX - dir.x, offY = velY - dir.y, offZ = (float)R(velZ - dir.z);
		Acceleration().x = (float)R((double)Acceleration().x - (float)R(offX * turn));
		Acceleration().y = (float)R((double)Acceleration().y - (float)R(offY * turn));
		Acceleration().z = (float)R(Acceleration().z - R(turn * offZ));
	}

	// Within a tick and a half of it, it slows: to half its speed once, and
	// to 200 units a second over its speed.
	if (R(R((double)AvgPhysicsTime() * speed) * 1.4) <= dist)
		return false;
	if (!bReducedSpeed())
	{
		DesiredSpeed() *= 0.5f;
		bReducedSpeed() = true;
	}
	if (speed > 0.0f)
		DesiredSpeed() = (float)std::min((double)DesiredSpeed(), R(200.0 / speed));
	return glider;
}

// The original's latent MoveTo, each tick (APawn::execPollMoveTo): a pawn
// walking around what it bumped (bAdvancedTactics) has its script's
// AlterDestination turn the destination for the tick.
bool UPawn::DeusExPollMoveTo()
{
	vec3 dest = Destination();
	if (bAdvancedTactics() && Physics() == PHYS_Walking)
		CallEvent(this, "AlterDestination");
	TickRotateTo(Destination());
	bool done = DeusExMoveToward(Destination());
	Destination() = dest;
	return done;
}

// The original's latent MoveToward, each tick (APawn::execPollMoveToward):
// toward where the target is -- a flyer to 0.7 of a pawn's height over its
// middle --, the destination turned as MoveTo's is; a pawn target leaves
// the speed as it was, and one in water is given up by a pawn that cannot
// swim.
bool UPawn::DeusExPollMoveToward()
{
	UActor* target = MoveTarget();
	if (!target)
		return true;

	Destination() = target->Location();
	if (Physics() == PHYS_Flying && UObject::TryCast<UPawn>(target))
		Destination().z += target->CollisionHeight() * 0.7f;
	else if (Physics() == PHYS_Spider)
		Destination() -= Floor() * target->CollisionRadius();
	Focus() = Destination();

	float desiredSpeed = DesiredSpeed();
	if (bAdvancedTactics() && Physics() == PHYS_Walking)
		CallEvent(this, "AlterDestination");
	TickRotateTo(Destination());
	bool done = DeusExMoveToward(Destination());

	target = MoveTarget();
	if (target)
	{
		Destination() = target->Location();
		if (UObject::TryCast<UPawn>(target))
		{
			DesiredSpeed() = desiredSpeed;
			if (!bCanSwim() && target->Region().Zone && target->Region().Zone->bWaterZone())
				MoveTimer() = -1.0f;
		}
	}
	return done;
}

void UPawn::MoveTo(const vec3& newDestination, float speed)
{
	MoveTarget() = nullptr;
	bReducedSpeed() = false;
	DesiredSpeed() = clamp(speed, 0.0f, MaxDesiredSpeed());
	Destination() = newDestination;
	Focus() = newDestination;
	SetMoveDuration(newDestination - Location());
	if (StateFrame)
		StateFrame->LatentState = LatentRunState::MoveTo;

	// Deus Ex's takes its first step at once, as the original's exec does.
	TickRotateTo(Focus());
	DeusExMoveToward(Destination());
}

void UPawn::MoveToward(UActor* newTarget, float speed)
{
	if (!newTarget)
		return;

	MoveTarget() = newTarget;
	Destination() = newTarget->Location();
	Focus() = newTarget->Location();
	bReducedSpeed() = false;
	DesiredSpeed() = clamp(speed, 0.0f, MaxDesiredSpeed());
	if (UObject::TryCast<UPawn>(newTarget))
		MoveTimer() = 1.2f;
	else
		SetMoveDuration(newTarget->Location() - Location());
	if (StateFrame)
		StateFrame->LatentState = LatentRunState::MoveToward;

	// Deus Ex's takes its first step at once, as the original's exec does.
	TickRotateTo(Focus());
	DeusExMoveToward(Destination());
}

// Each of Deus Ex's latent moves and turns takes its first step at once, as
// the original's exec functions do (Engine.dll 0x103bd5f0, 0x103bd8c0,
// 0x103bdec0, 0x103bdbf0): the pawn has begun to turn by the end of the tick
// its script asks in.
//
// The speed is set before the move's timer is, as the original's set it: the
// timer counts at the speed the strafe goes at. Deus Ex's strafes give their
// own speed; UE1's 0.8 of the most desired is the base.
void UPawn::StrafeFacing(const vec3& newDestination, UActor* newTarget, std::optional<float> desiredSpeed)
{
	if (!newTarget)
		return;

	bReducedSpeed() = false;
	DesiredSpeed() = bIsPlayer() ? MaxDesiredSpeed() : desiredSpeed.value_or(0.8f * MaxDesiredSpeed());
	SetMoveDuration(newDestination - Location());
	Destination() = newDestination;
	FaceTarget() = newTarget;
	Focus() = newTarget->Location();
	if (StateFrame)
		StateFrame->LatentState = LatentRunState::StrafeFacing;
	TickRotateTo(Focus());
	DeusExMoveToward(Destination());
}

void UPawn::StrafeTo(const vec3& newDestination, const vec3& newFocus, std::optional<float> desiredSpeed)
{
	MoveTarget() = nullptr;
	bReducedSpeed() = false;
	DesiredSpeed() = bIsPlayer() ? MaxDesiredSpeed() : desiredSpeed.value_or(0.8f * MaxDesiredSpeed());
	SetMoveDuration(newDestination - Location());
	if (StateFrame)
		StateFrame->LatentState = LatentRunState::StrafeTo;
	Destination() = newDestination;
	Focus() = newFocus;
	TickRotateTo(Focus());
	DeusExMoveToward(Destination());
}

void UPawn::TurnTo(const vec3& newFocus)
{
	MoveTarget() = nullptr;
	Focus() = newFocus;
	if (StateFrame)
		StateFrame->LatentState = LatentRunState::TurnTo;
	GlideTurning();
	TickRotateTo(Focus());
}

void UPawn::TurnToward(UActor* newTarget)
{
	if (!newTarget)
		return;

	FaceTarget() = newTarget;
	if (StateFrame)
		StateFrame->LatentState = LatentRunState::TurnToward;
	GlideTurning();
	Focus() = newTarget->Location();
	TickRotateTo(Focus());
}

void UPawn::WaitForLanding()
{
	// Deus Ex's waits only when falling, LongFall 2.5 s on (APawn::
	// execWaitForLanding 0x103bb6f0).
	LatentFloat() = 2.5f;
	if (Physics() != PHYS_Falling)
		return;
	if (StateFrame)
		StateFrame->LatentState = LatentRunState::WaitForLanding;
}

void UPawn::SetMoveDuration(const vec3& deltaMove)
{
	auto R = X87::Round;
	double scale = R((double)GetSpeed() * DesiredSpeed());
	MoveTimer() = scale == 0.0 ? 0.5f : (float)R(R(R(X87::Length(deltaMove) * 1.3) / scale) + 1.0);
}

float UPawn::GetSpeed()
{
	switch (Physics())
	{
	case PHYS_Walking:
	case PHYS_Falling:
	case PHYS_Spider:
		return GroundSpeed();
	case PHYS_Flying:
		return AirSpeed();
	case PHYS_Swimming:
		return WaterSpeed();
	default:
		// The original's setMoveTimer (0x103be160) times any other physics,
		// none among them, at 200 units a second
		return 200.0f;
	}
}
