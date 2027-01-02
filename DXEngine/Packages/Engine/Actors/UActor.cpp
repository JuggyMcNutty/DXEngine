
#include "Precomp.h"
#include "Utils/Random.h"
#include "UActor.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/Properties/UBoolProperty.h"
#include "Packages/Engine/UEventManager.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/Actors/USpawnNotify.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Info/UGameInfo.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Subsystems/UDXEngineAudioDevice.h"
#include "Utils/Logger.h"
#include "Network/NetDriver.h"
#include "Network/NetDemo.h"
#include "Engine.h"
#include "VM/ScriptCall.h"
#include "VM/Frame.h"

UActor* UActor::Spawn(UClass* SpawnClass, std::optional<UActor*> SpawnOwner, std::optional<vec3> SpawnLocation, std::optional<Rotator> SpawnRotation, bool noCollisionFail, bool remoteOwned, bool noInstigator)
{
	if (!SpawnClass || SpawnClass->ClsFlags & ClassFlags::Abstract)
	{
		LogMessage("Could not spawn class: " + (SpawnClass ? SpawnClass->Name.ToString() : std::string("null")));
		return nullptr;
	}

	// Deus Ex's SpawnActor refuses a class whose defaults are static or not
	// to be deleted, as the original's does out of the editor: a static
	// actor would never be ticked (ULevel::SortActors).
	UActor* defaults = SpawnClass->GetDefaultObject<UActor>();
	if (defaults->bStatic() || defaults->bNoDelete())
	{
		LogMessage("SpawnActor failed because class " + SpawnClass->Name.ToString() + " has bStatic or bNoDelete");
		return nullptr;
	}

	vec3 location = SpawnLocation ? *SpawnLocation : Location();
	Rotator rotation = SpawnRotation ? *SpawnRotation : Rotation();

	float radius = SpawnClass->GetDefaultObject<UActor>()->CollisionRadius();
	float height = SpawnClass->GetDefaultObject<UActor>()->CollisionHeight();
	bool bCollideWorld = SpawnClass->GetDefaultObject<UActor>()->bCollideWorld();
	bool bCollideWhenPlacing = SpawnClass->GetDefaultObject<UActor>()->bCollideWhenPlacing();
	// A client's spawn, and one the server's actor channel makes, stays where
	// asked.
	if ((bCollideWorld || bCollideWhenPlacing) && !noCollisionFail && Level()->NetMode() != NM_Client)
	{
		// Deus Ex fits it in as the original's SpawnActor does: FindSpot,
		// the spot as it is if the actor fits there already
		auto result = FindSpot(location, radius, height, true);
		if (!result.first)
		{
			LogMessage("Could not find usable location when trying to spawn: " + SpawnClass->Name.ToString());
			return nullptr;
		}
		location = result.second;
	}

	// In the package of the level it is spawned in, as the original's: an
	// actor the Entry level spawns is Entry's, not the map's.
	// Made as the original's SpawnActor makes one: transactional, for any
	// context -- client, server, editor -- and with a state frame
	// (InitExecution); a save then writes it as the original's does, which
	// the original's load needs to make it at all.
	Package* levelPackage = XLevel() && XLevel()->package ? XLevel()->package : engine->LevelPackage;
	NameString name = levelPackage->MakeUniqueObjectName(UObject::Cast<UClass>(SpawnClass));
	UActor* actor = UObject::Cast<UActor>(levelPackage->NewObject(name, UObject::Cast<UClass>(SpawnClass), ObjectFlags::Transactional | ObjectFlags::LoadContextFlags | ObjectFlags::HasStack, true));

	// An actor the server owns and this client copies has the roles turned.
	if (remoteOwned)
		std::swap(actor->Role(), actor->RemoteRole());

	actor->Outer() = XLevel()->Outer();
	actor->XLevel() = XLevel();
	actor->Level() = Level();
	// Tagged with its class's name for its spawn's events, as the original's
	// SpawnActor spawns any: a script's Spawn sets the tag asked after them
	// (NActor::Spawn).
	actor->Tag() = SpawnClass->Name;
	// Deus Ex's is not yet ticked, the opposite of the level's mark, as the
	// original's: the level's pass reaches it at the list's end and ticks it
	// the same frame.
	actor->bTicked() = !XLevel()->TickMark();
	actor->Instigator() = noInstigator ? nullptr : Instigator();
	actor->Brush() = nullptr;
	actor->Location() = location;
	actor->OldLocation() = location;
	actor->Rotation() = rotation;
	actor->Region().Zone = actor->Level();
	actor->Index = (int)XLevel()->Actors.size();
	XLevel()->Actors.push_back(actor);
	XLevel()->ActorsVersion++;
	XLevel()->Collision.AddToCollision(actor);

	actor->SetOwner(SpawnOwner.has_value() && SpawnOwner.value() ? *SpawnOwner : nullptr);

	if (Level()->bBegunPlay())
	{
		CallEvent(actor, EventName::Spawned);
		CallEvent(actor, EventName::PreBeginPlay);
		CallEvent(actor, EventName::BeginPlay);

		if (actor->bDeleteMe())
		{
			LogMessage("Object deleted itself during Spawn!");
			return nullptr;
		}

		// Its zone, entered from the level's own with that zone's events, as
		// the original's SpawnActor sets it (0x1039556c)
		actor->EnterSpawnZone();

		// Never drawn: -10, whatever the level's time, as the original's
		// SpawnActor sets it here, after BeginPlay and before PostBeginPlay
		// (Engine.dll 0x10394f60); the renderer keeps it from then on.
		actor->LastRenderTime() = -10.0f;
		CallEvent(actor, EventName::PostBeginPlay);

		// Deus Ex: spawned into something that stops it (its EncroachingOn
		// agrees), it is destroyed, as the original's SpawnActor does after
		// PostBeginPlay; what blocks it hears EncroachedBy
		if (!noCollisionFail && !actor->bDeleteMe() && actor->CheckEncroachment(actor->Location()))
		{
			actor->Destroy();
			return nullptr;
		}
		CallEvent(actor, EventName::SetInitialState);
		// Its base found before PostPostBeginPlay, as the original's SpawnActor
		// finds it (0x1039569c)
		actor->FindRestingBase();
		CallEvent(actor, "PostPostBeginPlay");
		XLevel()->SpawnedInTick(actor);

		static bool spawnNotificationLocked = false;
		if (!spawnNotificationLocked)
		{
			struct NotificationLockGuard
			{
				NotificationLockGuard() { spawnNotificationLocked = true; }
				~NotificationLockGuard() { spawnNotificationLocked = false; }
			} lockGuard;

			// Each notification's answer stands for the actor from then on, as
			// the original's SpawnActor has it: the next one is asked about it
			// and the spawn returns it. A None answer ends the walk, where the
			// original's next notification with a class faults on it. A
			// notification's class is the actor's or one it extends, by
			// pointer (ULevel::SpawnActor, Engine.dll 0x10394f60).
			for (USpawnNotify* notifyObj = Level()->SpawnNotify(); notifyObj != nullptr && actor; notifyObj = notifyObj->Next())
			{
				UClass* cls = notifyObj->ActorClass();
				if (cls && actor->IsA(cls))
					actor = UObject::Cast<UActor>(CallEvent(notifyObj, EventName::SpawnNotification, { ExpressionValue::ObjectValue(actor) }).ToObject());
			}
		}
	}
	else
		actor->LastRenderTime() = -10.0f;

	return actor;
}

// The original's ULevel::DestroyActor (0x10395ba0; dx-reverse-info/
// engine-dll.md, destroyed actors): bDeleteMe is set only at the end, so the
// actor still takes its events while it goes -- EndState, BaseChange, the
// Detach and LostChild of what stands on it and what it owns. A script that
// destroys it within any of them finishes the job, and this one stops there.
bool UActor::Destroy(bool netForce)
{
	if (bStatic() || bNoDelete())
		return false;
	if (bDeleteMe())
		return true;

	// Only an actor this side has the authority over goes, whatever the net
	// mode, unless forced or sent once to keep (bNetTemporary)
	// (0x10395c32-0x10395c44): a proxy's own Destroy, its life span's end
	// and its fall out of the world are refused, and it stays.
	if (Role() != ROLE_Authority && !netForce && !bNetTemporary())
		return false;

	// A player pawn with a live net connection has the connection closed
	// instead, as the original's DestroyActor has it (engine-dll.md,
	// destroyed actors): the pawn goes as the connection does
	// (NetServerLevel::NotifyConnectionClosed), so a kicked client is dropped,
	// not left in with the server replicating from a destroyed pawn's view
	if (engine->LevelNetDriver && !engine->LevelNetDriver->ServerConnection)
	{
		for (auto& connection : engine->LevelNetDriver->ClientConnections)
		{
			if (connection->Actor == this && connection->State != ConnectionState::Closed)
			{
				connection->State = ConnectionState::Closed;
				return false;
			}
		}
	}

	// Sent in no state too: the original's actor has a state frame, its class
	// its state, from before its spawn's events, so one gone before its first
	// state ends that (InitExecution, Core.dll 0x10150750)
	if ((StateFrame && StateFrame->Func) || TakesStateFrame())
	{
		CallEvent(this, EventName::EndState);
		if (bDeleteMe())
			return true;
	}

	if (ActorBase())
	{
		SetBase(nullptr, true);
		if (bDeleteMe())
			return true;
	}
	// Every actor standing on it set free in one pass over them, as the
	// original's: one whose BaseChange bases it on the dying actor again
	// (DeusEx.Fire's does) stays, its base made None with the other
	// references to the destroyed (ULevel::CleanupDestroyed). A loop until
	// none stands on it never ended on such an actor.
	{
		Array<UActor*> standing = BasedActors;
		for (UActor* actor : standing)
		{
			if (actor->ActorBase() == this)
			{
				actor->SetBase(nullptr, true);
				if (bDeleteMe())
					return true;
			}
		}
	}

	ULevel* level = XLevel();

	RemoveFromBspNode();
	level->Collision.RemoveFromCollision(this);
	// A Deus Ex mover stays filed in the BSP, the tracker not told
	// (BrushTracker)

	CallEvent(this, EventName::Destroyed);
	if (bDeleteMe())
		return true;

	// What it owns loses its owner, and what touches it is untouched, the
	// actor itself told nothing, in the level's order.
	for (size_t i = 0; i < level->Actors.size(); i++)
	{
		UActor* actor = level->Actors[i];
		if (!actor)
			continue;
		if (actor->Owner() == this)
		{
			actor->SetOwner(nullptr);
			if (bDeleteMe())
				return true;
		}
		else
		{
			for (int j = 0; j < TouchingArraySize; j++)
			{
				if (actor->Touching()[j] == this)
				{
					UnTouch(actor, false);
					if (bDeleteMe())
						return true;
				}
			}
		}
	}

	// Its owner loses it; it keeps its Owner.
	if (UActor* owner = Owner())
	{
		CallEvent(owner, EventName::LostChild, { ExpressionValue::ObjectValue(this) });
		if (bDeleteMe())
			return true;
		owner->RemoveChildActor(this);
	}

	// A server's clients' channels for it close, and a recording's (ULevel::
	// DestroyActor, Engine.dll 0x10395ba0).
	if (engine->LevelNetDriver)
		engine->LevelNetDriver->NotifyActorDestroyed(this);
	if (engine->LevelDemoDriver && !engine->LevelDemoDriver->ServerConnection && level == engine->Level)
		engine->LevelDemoDriver->NotifyActorDestroyed(this);

	if (Index == -1)
		throw std::runtime_error("Actor index was never set!");
	level->Actors[Index] = nullptr;
	level->ActorsVersion++;
	level->ActorsHaveHoles = true;
	bDeleteMe() = true;

	// An event above (Destroyed, an owned actor's SetOwner, UnTouch,
	// LostChild) may have moved or re-collided the actor, filing it in the
	// hash and a BSP node again: out once more, now that bDeleteMe keeps it
	// out of the hash (AddToCollision) and its emptied slot in the level's
	// actors out of the render's filing in the BSP (UpdateBspInfo's
	// callers), so no cell points at it once it is freed.
	RemoveFromBspNode();
	level->Collision.RemoveFromCollision(this);

	if (engine->audiodev)
		engine->audiodev->ActorDestroyed(this);

	// To the level's chain of the destroyed: the event manager is told, and
	// live actors' references made None, when the chain is cleaned up
	// (ULevel::CleanupDestroyed).
	Deleted() = level->FirstDeleted;
	level->FirstDeleted = this;

	ActorDestroyed();
	level->DeletedCount++;

	return true;
}

// The original's RandomBiasedRotation (0x1036d030): yaw up to half a turn
// (32,768) either way and pitch up to a quarter (16,384). A distribution of
// 0 spreads the offset evenly over the range, 1 gives the centre: with
// a = (1 + d) / 2 and a uniform fraction x of the range, the offset is
// x(1 - a)/a up to a, and (1 - a) + (x - a)a/(1 - a) above.
Rotator UActor::RandomBiasedRotation(int centralYaw, float yawDistribution, int centralPitch, float pitchDistribution)
{
	// One draw an axis: twice it less one, its size the fraction and its sign
	// the side, 32,767 (16,383) one way and 32,768 (16,384) the other
	auto biasedOffset = [](float distribution, double range) -> int
	{
		double d = std::clamp(distribution, 0.0f, 1.0f);
		float a = (float)((d + 1.0) * 0.5);
		double drawn = FRand();
		drawn = drawn + drawn - 1.0;
		double x = std::abs(drawn);
		double over = 1.0 - a;
		double fraction = x <= a ? over * x / a : (x - a) * a / over + over;
		return (int)(fraction * ((float)drawn >= 0.0f ? range - 1.0 : -range));
	};
	int yaw = biasedOffset(yawDistribution, 32768.0);
	int pitch = biasedOffset(pitchDistribution, 16384.0);
	return Rotator(centralPitch + pitch, centralYaw + yaw, 0);
}

double UActor::LevelSeconds()
{
	return XLevel()->Light.LevelSeconds(Level()->TimeSeconds());
}

bool UActor::InStasis()
{
	// The original's InStasis, all of which must hold: bStasis;
	// bForceStasis, or physics none or rotating; not drawn for 5 s; its
	// zone not drawn for 5 s, or more than 1,200 units from the player;
	// single player.
	if (!bStasis() || Level()->NetMode() != NM_Standalone)
		return false;
	if (!bForceStasis() && Physics() != PHYS_None && Physics() != PHYS_Rotating)
		return false;
	// By the level's time as a double (0x1036bfe9, 0x1036c030)
	double now = LevelSeconds();
	if (!(now - LastRenderTime() > 5.0)) // five to the tick is not yet over
		return false;
	auto& zones = XLevel()->Model->Zones;
	int zone = Region().ZoneNumber;
	bool zoneDrawn = zone >= 0 && (size_t)zone < zones.size() && !(now - zones[zone].LastRenderTime > 5.0);
	return !zoneDrawn || DistanceFromPlayer() > 1200.0f;
}

bool UActor::IsTransient()
{
	if (!TransientPropSearched)
	{
		TransientPropSearched = 1;
		for (UStruct* s = Class; s && TransientPropOffset.DataOffset == ~(size_t)0; s = s->StructParent)
		{
			for (UProperty* prop : s->Properties)
			{
				if (prop->Name == "bTransient" && UObject::TryCast<UBoolProperty>(prop))
				{
					TransientPropOffset = prop->DataOffset;
					break;
				}
			}
		}
	}
	return TransientPropOffset.DataOffset != ~(size_t)0 && BoolValue(TransientPropOffset);
}

bool UActor::StartTick()
{
	ULevel* level = XLevel();

	// Nothing else for an actor in stasis -- no script tick, physics,
	// animation or timers -- and a transient one (the rats a container lets
	// out) of a role of simulated proxy or more destroyed (0x103a1ad1-
	// 0x103a1ae7). It counts as ticked, its mark left as it was.
	if (InStasis())
	{
		if (IsTransient() && Role() >= ROLE_SimulatedProxy)
			Destroy();
		level->TickStarted(this, ULevel::TickStart::Stasis);
		return false;
	}

	if (Owner() && Owner()->bTicked() != level->TickMark())
	{
		level->TickStarted(this, ULevel::TickStart::Waiting);
		return false;
	}

	bTicked() = level->TickMark();
	level->TickStarted(this, ULevel::TickStart::Ticked);
	return true;
}

void UActor::PollLatentAction(float elapsed)
{
	if (StateFrame->LatentState == LatentRunState::Sleep)
	{
		// The original's PollSleep (Engine.dll 0x103e0020): LatentFloat less the
		// tick's time, the sleep over once under half the tick is left
		double left = (double)LatentFloat() - elapsed;
		LatentFloat() = (float)left;
		if (elapsed * 0.5 > left)
			StateFrame->LatentState = LatentRunState::Continue;
	}
	else if (StateFrame->LatentState == LatentRunState::FinishAnim)
	{
		// The original's PollFinishAnim (Engine.dll 0x103e00a0): the wait
		// over once bAnimFinished is set, as the tick's animation, its
		// AnimEnd and the script's Tick leave it: an AnimEnd that starts
		// another animation clears it, and the wait goes on for that one
		if (bAnimFinished())
			StateFrame->LatentState = LatentRunState::Continue;
	}
	else if (StateFrame->LatentState == LatentRunState::FinishInterpolation)
	{
		if (!bInterpolating())
			StateFrame->LatentState = LatentRunState::Continue;
	}
}

void UActor::Tick(float elapsed)
{
	// Deus Ex's tick starts as the original's AActor::Tick does; a pawn's
	// starts in UPawn::Tick, before its own work.
	if (!bIsPawn() && !StartTick())
		return;

	// The main animation, then the blend slots with the passes and the time
	// it leaves them (TickAnimation)
	TickAnimation(elapsed);

	// Copies tick as the original's do, by their roles alone, whatever the
	// net mode: a pawn that is a simulated proxy (AActor::Tick 0x103a1fd2)
	// -- on a client another player's pawn -- moves along its velocity
	// (moveSmooth, its bJustTeleported kept, 0x103a2172), falling at half
	// the zone's gravity when off the ground, and runs its Tick, nothing
	// more.
	if (Role() == ROLE_SimulatedProxy && bIsPawn())
	{
		if (UPawn* pawn = UObject::TryCast<UPawn>(this))
		{
			UZoneInfo* zone = Region().Zone;
			if (pawn->bIsPlayer() && !pawn->bCanFly() && !(zone && zone->bWaterZone()))
			{
				TraceFlags flags;
				flags.movers = true;
				flags.world = true;
				vec3 extent(CollisionRadius(), CollisionRadius(), CollisionHeight());
				CollisionHit hit = XLevel()->Collision.TraceFirstHit(Location(), Location() - vec3(0.0f, 0.0f, 8.0f), this, extent, flags);
				if ((hit.Fraction == 1.0f || hit.Normal.z < 0.7f) && zone)
					Velocity() += zone->ZoneGravity() * (0.5f * elapsed);
			}
			TryMoveSmooth(Velocity() * elapsed);
			if (IsEventEnabled(EventName::Tick))
				CallEvent(this, EventName::Tick, { ExpressionValue::FloatValue(elapsed) });
			return;
		}
	}

	// An actor whose remote role is autonomous (0x103a23ce) -- on a server a
	// client's own pawn, whose Player is its connection; a viewport's player
	// is spawned with the remote role simulated (0x1038bf92) -- runs its
	// state code and timer, nothing more: it moves by the client's moves
	// (ServerMove). With any role but the authority it runs none of it
	// (0x103a23de). A player viewing a pawn first takes that pawn's view
	// rotation, eye height and weapon's offset (0x103a23e6-0x103a249c),
	// which go to its client for PlayerCalcView to put on the pawn there:
	// with no weapon the offset stays as it was.
	bool clientsPawn = RemoteRole() == ROLE_AutonomousProxy;
	if (clientsPawn)
	{
		if (Role() != ROLE_Authority)
			return;
		UPlayerPawn* viewer = UObject::TryCast<UPlayerPawn>(this);
		if (UPawn* viewed = viewer ? UObject::TryCast<UPawn>(viewer->ViewTarget()) : nullptr)
		{
			viewer->TargetViewRotation() = viewed->ViewRotation();
			viewer->TargetEyeHeight() = viewed->EyeHeight();
			if (UWeapon* weapon = viewed->Weapon())
				viewer->TargetWeaponViewOffset() = weapon->PlayerViewOffset();
		}
	}
	// Else a dumb proxy only falls (0x103a2524).
	else if (Role() < ROLE_SimulatedProxy)
	{
		if (Physics() == PHYS_Falling)
			TickPhysics(elapsed);
		return;
	}

	// Deus Ex's local player reads its input and runs PlayerTick here, before
	// its state code and physics, in place of Tick, as the original's actor
	// tick has it: its physics take the move it makes the same tick, where
	// DXEngine took it a tick later.
	UPlayerPawn* player = UObject::TryCast<UPlayerPawn>(this);
	if (player && player->TickInput(elapsed))
	{
	}
	else if (!clientsPawn && Role() >= ROLE_SimulatedProxy && IsEventEnabled(EventName::Tick))
	{
		CallEvent(this, EventName::Tick, { ExpressionValue::FloatValue(elapsed) });
	}

	if (StateFrame)
	{
		// The pending latent action ticks first, then the state code runs,
		// as the original's ProcessState (Engine.dll 0x103e5b60) follows the
		// animation and the script's Tick: a Tick, an AnimEnd or a notify
		// that changes state or the move's goal moves the pawn by it at once.
		// Both with the authority, or in a simulated state alone
		// (0x103e5b9c-0x103e5ba9): a proxy in any other state -- on a client
		// its own player's pawn too -- neither counts down its latent action
		// nor runs its code.
		bool runs = Role() == ROLE_Authority;
		if (!runs)
		{
			UState* state = UObject::TryCast<UState>(StateFrame->State);
			runs = state && AllFlags(state->StateFlags, ScriptStateFlags::Simulated);
		}
		if (runs && !bDeleteMe())
			PollLatentAction(elapsed);

		if (runs && StateFrame->LatentState == LatentRunState::Continue)
		{
			StateFrame->Tick();
		}
	}

	// Then, as the original's (Engine.dll AActor::Tick 0x103a1aa0): the
	// timer, once a tick however many of its periods passed, the counter
	// keeping what is left; the life span, which destroys the actor when it
	// runs out, and the tick ends there, destroyed or not (0x103a2731-
	// 0x103a2757): a proxy, which Destroy refuses, stays, and expires again
	// each tick, its state code and timer going on and its physics stopped;
	// then physics.
	if (TimerRate() > 0.0f)
	{
		// The sum as the x87 holds it is what is tested and divided, not the
		// float kept of it (0x103a26ab): one a hair under the rate waits a tick
		double counted = (double)TimerCounter() + elapsed;
		TimerCounter() = (float)counted;
		if (!(counted < TimerRate()))
		{
			int periods = (int)(counted / TimerRate());
			TimerCounter() = (float)(counted - (double)periods * TimerRate());
			if (periods != 0 && !bTimerLoop())
				TimerRate() = 0.0f;
			CallEvent(this, EventName::Timer);
		}
	}

	// The life span less the tick, as the x87 holds it, is stored as a
	// float, and that difference -- not the float -- 0.0001 or less to the
	// double's compare (C0 or C3, a NaN too) expires the actor; a NaN life
	// span compares equal to 0 and is never counted down (0x103a270b-
	// 0x103a272f). With the original's ticks of 5 ms or more a difference
	// near 0.0001 is a multiple of 2^-31, none of which lies between 0.0001
	// and the float above it, so there the float's test agrees; a tick
	// under 2^-16 s, which DXEngine's have no floor against, can fall there.
	if (!clientsPawn && !X87::Equal(LifeSpan(), 0.0))
	{
		double left = X87::Round((double)LifeSpan() - elapsed);
		LifeSpan() = (float)left;
		if (X87::Under(left, 0.0001) || X87::Equal(left, 0.0001))
		{
			CallEvent(this, EventName::Expired);
			Destroy();
			return;
		}
	}

	// An actor destroyed in its own tick (its state's code, its timer) ticks on
	// to the end, as the original's: one still walking looks for its floor,
	// which is sent SupportActor. Events to it are not taken (TakenEvent), its
	// zone not set (UpdateActorZone), a fall ends (0x103d1ca2), and a
	// projectile hits nothing (0x103d48de).
	// An autonomous proxy -- on a client its own player's pawn -- has its
	// physics in its own moves (AutonomousPhysics), not here (0x103a2763).
	if (Role() != ROLE_AutonomousProxy && !clientsPawn)
		TickPhysics(elapsed);

	// A demo's playback: a player pawn of the authority -- a third person's
	// spectator -- viewing a pawn, not from behind, takes that pawn's view as
	// a server's copy of a client's pawn does, for PlayerCalcView
	// (0x103a2793-0x103a2888).
	if (Role() == ROLE_Authority && engine->LevelDemoDriver && engine->LevelDemoDriver->ServerConnection && XLevel() == engine->Level)
	{
		UPlayerPawn* viewer = UObject::TryCast<UPlayerPawn>(this);
		UPawn* viewed = viewer && !viewer->bBehindView() ? UObject::TryCast<UPawn>(viewer->ViewTarget()) : nullptr;
		if (viewed)
		{
			viewer->TargetViewRotation() = viewed->ViewRotation();
			viewer->TargetEyeHeight() = viewed->EyeHeight();
			if (UWeapon* weapon = viewed->Weapon())
				viewer->TargetWeaponViewOffset() = weapon->PlayerViewOffset();
		}
	}
}

// The script's Move (AActor::execMove, Engine.dll 0x103e3030): a MoveActor
// of the delta with the actor's own rotation, nothing passed over, failing
// allowed -- held off 2 units short of what blocks it as every move, and
// its answer whether the actor moved at all, not only the whole way
// (dx-reverse-info/engine-dll.md, moving).
bool UActor::Move(const vec3& delta)
{
	CollisionHit hit = TryMoveHeldOff(delta);
	return hit.Fraction > 0.0f && !hit.Refused;
}

// The script's MoveSmooth (AActor::execMoveSmooth, Engine.dll 0x103c8e10):
// bJustTeleported cleared, then moveSmooth, its answer whether the first
// move went at all.
bool UActor::MoveSmooth(const vec3& delta)
{
	bJustTeleported() = false;
	CollisionHit hit = TryMoveSmooth(delta);
	return hit.Fraction > 0.0f && !hit.Refused;
}

void UActor::MakeNoise(float loudness)
{
	UPawn* noisePawn = UObject::Cast<UPawn>(Instigator());

	if (!noisePawn || Level()->NetMode() == NM_Client)
		return;

	double currentTime = LevelSeconds();
	vec3 delta1 = noisePawn->noise1spot() - Location();
	vec3 delta2 = noisePawn->noise2spot() - Location();
	if ((noisePawn->noise1time() > currentTime - 0.2 && dot(delta1, delta1) < 2500.0f && noisePawn->noise1loudness() >= 0.9f * loudness) ||
		(noisePawn->noise2time() > currentTime - 0.2 && dot(delta2, delta2) < 2500.0f && noisePawn->noise2loudness() >= 0.9f * loudness))
	{
		return;
	}

	if (noisePawn->noise1time() < currentTime - 0.18)
	{
		noisePawn->noise1time() = (float)currentTime;
		noisePawn->noise1spot() = Location();
		noisePawn->noise1loudness() = loudness;
	}
	else if (noisePawn->noise2time() < currentTime - 0.18)
	{
		noisePawn->noise2time() = (float)currentTime;
		noisePawn->noise2spot() = Location();
		noisePawn->noise2loudness() = loudness;
	}
	// Both slots new: the first's again where it was made and no louder,
	// else the first where the second's is no louder -- the first, not the
	// second, as the original's CheckNoiseHearing has it (0x103bfd64)
	else if (dot(delta1, delta1) < 2500.0f && noisePawn->noise1loudness() <= loudness)
	{
		noisePawn->noise1time() = (float)currentTime;
		noisePawn->noise1spot() = Location();
		noisePawn->noise1loudness() = loudness;
	}
	else if (noisePawn->noise2loudness() <= loudness)
	{
		noisePawn->noise1time() = (float)currentTime;
		noisePawn->noise1spot() = Location();
		noisePawn->noise1loudness() = loudness;
	}

	// The pawns' hearing, timed for STAT GLOBAL's See, as the original's
	// CheckNoiseHearing (Engine.dll 0x103bfb26-0x103bfc72)
	StatClock clock(XLevel()->Stats.See);
	for (UPawn* pawn = Level()->PawnList(); pawn != nullptr; pawn = pawn->nextPawn())
	{
		if (pawn != noisePawn && pawn->IsEventEnabled(EventName::HearNoise) && pawn->CanHearNoise(this, loudness))
		{
			CallEvent(pawn, EventName::HearNoise, { ExpressionValue::FloatValue(loudness), ExpressionValue::ObjectValue(this) });
		}
	}
}

bool UActor::PlayerCanSeeMe()
{
	// Deus Ex's as the original's (AActor::execPlayerCanSeeMe and
	// TestCanSeeMe; dx-reverse-info/engine-dll.md, the senses): a player sees
	// what it views through; else what lies within (collision radius + 3.6)
	// x 100,000 squared units and -- its view not behind -- within 60 degrees
	// of the view's line either way, if its LineOfSightTo finds it. The local
	// player asks, alone or on a client for what is its own there (temporary
	// or its authority); a net game's server, each player. DXEngine's asked
	// every pawn within 500 units in a cone that took a length for a cosine,
	// so a player looking never saw anything.
	auto testCanSeeMe = [&](UPlayerPawn* viewer)
	{
		if (!viewer)
			return false;
		if (viewer->ViewTarget() == this)
			return true;
		vec3 d = Location() - viewer->Location();
		float distSq = dot(d, d);
		if ((CollisionRadius() + 3.6f) * 100000.0f <= distSq)
			return false;
		if (!viewer->bBehindView())
		{
			float along = dot(Coords::Rotation(viewer->ViewRotation()).XAxis, d);
			if (distSq * 0.25f > along * along)
				return false;
		}
		return viewer->LineOfSightTo(this, false);
	};

	uint8_t netMode = Level()->NetMode();
	if (netMode == NM_Standalone || (netMode == NM_Client && (bNetTemporary() || Role() == ROLE_Authority)))
		return testCanSeeMe(UObject::TryCast<UPlayerPawn>(engine->viewport->Actor()));
	for (UPawn* pawn = Level()->PawnList(); pawn != nullptr; pawn = pawn->nextPawn())
	{
		if (testCanSeeMe(UObject::TryCast<UPlayerPawn>(pawn)))
			return true;
	}
	return false;
}

void UActor::HearSound(int id, USound* sound, const vec3& parameters, float radiusSq, bool viewportsOnly, UPawn* skip)
{
	if (viewportsOnly)
	{
		UPlayerPawn* player = engine->viewport ? engine->viewport->Actor() : nullptr;
		if (player && player->XLevel() == XLevel())
			CheckHearSound(player, id, sound, parameters, radiusSq);
		return;
	}
	for (UPawn* pawn = Level()->PawnList(); pawn != nullptr; pawn = pawn->nextPawn())
	{
		if (pawn->bIsPlayer() && pawn != skip)
			CheckHearSound(pawn, id, sound, parameters, radiusSq);
	}
}

void UActor::CheckHearSound(UPawn* hearer, int id, USound* sound, vec3 parameters, float radiusSq)
{
	// The listener: a player's view target if it has one, else the hearer,
	// at its location, not its eyes. It hears within the radius / sqrt(1.3).
	UActor* listener = hearer;
	if (UPlayerPawn* player = UObject::TryCast<UPlayerPawn>(hearer))
	{
		if (player->ViewTarget())
			listener = player->ViewTarget();
	}
	double dx = (double)listener->Location().x - Location().x;
	double dy = (double)listener->Location().y - Location().y;
	double dz = (double)listener->Location().z - Location().z;
	float distSq = (float)(dy * dy + dz * dz + dx * dx);
	double range = (float)((double)radiusSq * (1.0f / 1.3f));
	if (!(distSq < range))
		return;

	// Behind the level's BSP (FastTrace's line), at 0.35 of the volume, and
	// within 0.6 of the squared range but for the actor's instigator, the
	// range's edge included.
	if (!FastTrace(listener->Location(), Location()))
	{
		parameters.x *= 0.35f;
		if (Instigator() != hearer)
			range *= 0.6f;
		if (!(distSq <= range))
			return;
	}

	// An event: it waits for the level to begin play, as the original's, and
	// a remote player's goes to its client (Pawn.ClientHearSound is
	// replicated), where its native plays it.
	CallEvent(hearer, "ClientHearSound", {
		ExpressionValue::ObjectValue(this), ExpressionValue::IntValue(id), ExpressionValue::ObjectValue(sound),
		ExpressionValue::VectorValue(Location()), ExpressionValue::VectorValue(parameters) });
}

void UActor::AIClearEvent(const NameString& eventName)
{
	if (UEventManager* manager = UEventManager::Get(XLevel()))
		manager->ClearEvent(this, eventName);
}

void UActor::AIClearEventCallback(const NameString& eventName)
{
	if (UEventManager* manager = UEventManager::Get(XLevel()))
		manager->ClearEventCallback(this, eventName);
}

void UActor::AIEndEvent(const NameString& eventName, uint8_t eventType)
{
	if (UEventManager* manager = UEventManager::Get(XLevel()))
		manager->EndEvent(this, eventName, eventType);
}

static float AILightAt(UActor* actor, const vec3& location);

float UActor::AIGetLightLevel(const vec3& Location)
{
	// The light the AI-sight work computes for AIVisibility (engine-dll.md,
	// Small); no game script calls this one directly.
	return AILightAt(this, Location);
}

void UActor::AISendEvent(const NameString& eventName, uint8_t eventType, std::optional<float> Value, std::optional<float> Radius)
{
	if (UEventManager* manager = UEventManager::Get(XLevel()))
		manager->SendEvent(this, eventName, eventType, Value.value_or(1.0f), Radius.value_or(800.0f), false);
}

void UActor::AISetEventCallback(const NameString& eventName, const NameString& callback, std::optional<NameString> scoreCallback, std::optional<bool> bCheckVisibility, std::optional<bool> bCheckDir, std::optional<bool> bCheckCylinder, std::optional<bool> bCheckLOS)
{
	if (UEventManager* manager = UEventManager::Get(XLevel()))
		manager->SetEventCallback(this, eventName, callback, scoreCallback.value_or(NameString()), bCheckVisibility.value_or(true), bCheckDir.value_or(true), bCheckCylinder.value_or(false), bCheckLOS.value_or(true));
}

void UActor::AIStartEvent(const NameString& eventName, uint8_t eventType, std::optional<float> Value, std::optional<float> Radius)
{
	if (UEventManager* manager = UEventManager::Get(XLevel()))
		manager->SendEvent(this, eventName, eventType, Value.value_or(1.0f), Radius.value_or(800.0f), true);
}

// A light's share of what the AI sees by, 0 to 1: its brightness, a third of
// it for a fully saturated colour and all of it for white, as the original's
// x87 works it out and hands it on, unrounded (Engine.dll 0x1036bc50).
static double AILuminance(uint8_t brightness, uint8_t saturation)
{
	return X87::Round(X87::Round((saturation + 127.5) * (1.0 / 382.5)) * X87::Round(brightness * (1.0 / 255.0)));
}

// The light on an actor at a location, 0 to 1, as Deus Ex's AI sees it
// (AActor::AIGetLightLevel, Engine.dll 0x1036b980, which serves
// AIVisibility): half of each light reaching it -- a static one only with no
// wall or mover between -- the nearer its middle the more, and twice the
// zone's ambient light. An unlit actor is always lit.
static float AILightAt(UActor* actor, const vec3& location)
{
	float lights = 1.0f;
	if (!actor->bUnlit())
	{
		// Every actor of the level with a light type and a brightness, but
		// the actor itself, walked at each call in the list's order: a light
		// switched on or moved counts at once, and every light before a
		// level's first frame (LightTreeConsole, LightStartConsole). The
		// squared radius and distance, each stored as a float, the light's
		// term then summed as the x87 holds it and the sum stored as a float,
		// one rounding a term (0x1036ba1b-0x1036bafb).
		ULevel* level = actor->XLevel();
		float sum = 0.0f;
		for (UActor* light : level->Actors)
		{
			if (!light || light->LightType() == LT_None || light->LightBrightness() == 0 || light == actor)
				continue;

			double radius = light->WorldLightRadius();
			float radiusSq = (float)X87::Round(radius * radius);
			const vec3& at = light->Location();
			double dx = X87::Round((double)location.x - at.x);
			double dy = X87::Round((double)location.y - at.y);
			double dz = X87::Round((double)location.z - at.z);
			float distSq = (float)X87::Round(X87::Round(X87::Round(dx * dx) + X87::Round(dy * dy)) + X87::Round(dz * dz));
			if (!(radiusSq > distSq))
				continue;

			if (light->bStatic())
			{
				const TraceFlags flags = { .movers = true, .world = true };
				CollisionHit hit = level->Collision.TraceFirstHit(light->Location(), location, actor, vec3(0.0f), flags);
				if (hit.Actor || hit.Node)
					continue;
			}

			// 1 less the root of their ratio, stored as a float
			double root = X87::Round(std::sqrt(X87::Round((double)distSq / radiusSq)));
			float falloff = (float)X87::Round(1.0 - root);
			sum = (float)X87::Round(X87::Round(AILuminance(light->LightBrightness(), light->LightSaturation()) * falloff) + sum);
		}
		lights = (float)X87::Round(sum * 0.5);
	}

	// Twice the zone's ambient light added as the x87 holds it, held to 0
	// to 1, what is not a number 0 (0x1036bb1f-0x1036bb78)
	UZoneInfo* zone = actor->Region().Zone;
	double ambient = zone ? AILuminance(zone->AmbientBrightness(), zone->AmbientSaturation()) : 0.0;
	double total = X87::Round(X87::Round(ambient * 2.0) + lights);
	if (X87::Under(total, 0.0))
		return 0.0f;
	if (X87::Under(total, 1.0))
		return (float)total;
	return 1.0f;
}

// How visible this actor is to Deus Ex's AI, 0 to 1 (Engine.dll
// AActor::AIVisibility): the light on it, found again a quarter second after
// the last finding and eased from one finding to the next, and with
// bIncludeVelocity (the default) up to half again as much when it moves at
// 30 to 200 units a second.
float UActor::AIVisibility(std::optional<bool> bIncludeVelocity)
{
	const float period = 0.25f;
	float now = Level()->TimeSeconds();
	float elapsed = now - VisUpdateTime();
	float visibility;
	if (elapsed > period * 2.0f)
	{
		VisUpdateTime() = now;
		visibility = AILightAt(this, Location());
		CurrentVisibility() = visibility;
		LastVisibility() = visibility;
	}
	else if (elapsed > period)
	{
		LastVisibility() = CurrentVisibility();
		VisUpdateTime() = now;
		CurrentVisibility() = AILightAt(this, Location());
		visibility = LastVisibility();
	}
	else
	{
		visibility = (CurrentVisibility() - LastVisibility()) * (elapsed / period) + LastVisibility();
	}

	if (bIncludeVelocity.value_or(true))
	{
		float speed = length(Velocity());
		float factor = std::clamp((speed - 30.0f) / (200.0f - 30.0f), 0.0f, 1.0f);
		visibility += factor * visibility * 0.5f;
	}
	return std::clamp(visibility, 0.0f, 1.0f);
}

void UActor::Mark(GCMarker& marker)
{
	UObject::Mark(marker);
	marker.SetField("ChildActors");
	marker.MarkArray(ChildActors);
	marker.SetField("BasedActors");
	marker.MarkArray(BasedActors);
	marker.SetField("TouchingLights");
	size_t before = TouchingLights.List.size();
	marker.MarkArray(TouchingLights.List);
	if (TouchingLights.List.size() != before)
		TouchingLights.NeedsUpdate = true;
	marker.SetField("MeshLights");
	size_t out = 0;
	for (size_t i = 0; i < MeshLights.List.size(); i++)
	{
		marker.Mark(MeshLights.List[i].Light);
		if (MeshLights.List[i].Light)
			MeshLights.List[out++] = MeshLights.List[i];
	}
	MeshLights.List.resize(out);
	marker.SetField("BspInfo");
	marker.MarkConst(BspInfo.Prev);
	marker.MarkConst(BspInfo.Next);
}
