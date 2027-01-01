
#include "Precomp.h"
#include "Lockstep.h"
#include "ULevel.h"
#include "Packages/HX/HXGame.h"
#include <functional>
#include "Packages/Extension/UPlayerPawnExt.h"
#include "Packages/Extension/Windows/TabGroup/URootWindow.h"
#include "Packages/Core/UClass.h"
#include "Packages/Engine/Actors/UDecal.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/NavigationPoint/UNavigationPoint.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/UEventManager.h"
#include "Packages/Engine/UViewport.h"
#include "Engine.h"
#include "VM/Frame.h"
#include "VM/ScriptCall.h"
#include <optional>

ULevel::ULevel(NameString name, UClass* base, ObjectFlags flags) : ULevelBase(name, base, flags)
{
	Collision.SetLevel(this);
	Light.SetLevel(this);
}

void ULevel::Load(ObjectStream* stream)
{
	ULevelBase::Load(stream);

	Model = stream->ReadObject<UModel>();

	if (Model)
		Model->LoadNow();

	int count = stream->ReadIndex();
	for (int i = 0; i < count; i++)
	{
		LevelReachSpec spec;
		spec.distance = stream->ReadInt32();
		spec.startActor = stream->ReadObject<UNavigationPoint>();
		spec.endActor = stream->ReadObject<UNavigationPoint>();
		spec.collisionRadius = stream->ReadInt32();
		spec.collisionHeight = stream->ReadInt32();
		spec.reachFlags = stream->ReadInt32();
		spec.bPruned = stream->ReadInt8();
		ReachSpecs.push_back(spec);
	}
}

void ULevel::Save(PackageStreamWriter* stream)
{
	ULevelBase::Save(stream);
	stream->WriteObject(Model);
	stream->WriteIndex((int)ReachSpecs.size());
	for (const LevelReachSpec& spec : ReachSpecs)
	{
		stream->WriteInt32(spec.distance);
		stream->WriteObject(spec.startActor);
		stream->WriteObject(spec.endActor);
		stream->WriteInt32(spec.collisionRadius);
		stream->WriteInt32(spec.collisionHeight);
		stream->WriteInt32(spec.reachFlags);
		stream->WriteInt8(spec.bPruned);
	}

	// The rest of the original's ULevel::Serialize (Engine.dll 0x1039d560),
	// which its load of a save reads on: the level's time as a float, the
	// first deleted actor, sixteen text blocks and the travel info. DXEngine
	// wrote none of it, and the original's load read on into the next export.
	ULevelInfo* levelInfo = Actors.empty() ? nullptr : UObject::TryCast<ULevelInfo>(Actors[0]);
	stream->WriteFloat(levelInfo ? levelInfo->TimeSeconds() : 0.0f);
	stream->WriteObject(nullptr);
	for (int i = 0; i < 16; i++)
		stream->WriteObject(nullptr);
	stream->WriteIndex((int)TravelInfo.size());
	for (const auto& info : TravelInfo)
	{
		stream->WriteString(info.first);
		stream->WriteString(info.second);
	}
}

void ULevel::Tick(float elapsed, bool gamePaused)
{
	Lockstep::BeginLevel(this, engine->Level == this);
	// The tick counts its own jumps, as the original's (ULevel::Tick)
	Frame::InitRunaway();

	// Its figures cleared, the events' time with them, as the original's
	// tick begins with its InitStats (Engine.dll 0x103a523b, 0x103a06b0)
	Stats = {};
	ScriptStatTime = 0.0;

	// The actors' step is at most 0.4 s, as the original's level tick holds
	// it, the level's clock taking the whole time: a long frame -- a load, a
	// hitch -- moves nothing further. Its floor of 5 ms is not carried: above
	// 200 frames a second it would run the game fast.
	// Lockstep has it, to tick a slowed level as the original does.
	elapsed = std::min(elapsed, 0.4f);
	if (Lockstep::On)
		elapsed = std::max(elapsed, 0.005f);

	inTick = true;
	TickDeusEx(elapsed, gamePaused);
	inTick = false;

	// Without a nulled slot the compacted list is the same list; the first
	// dynamic actor moves down by the static slots emptied before it.
	if (ActorsHaveHoles)
	{
		Array<UActor*> newActorList;
		newActorList.reserve(Actors.size());
		size_t firstDynamic = 0;
		for (size_t i = 0; i < Actors.size(); i++)
		{
			if (i == FirstDynamicActor)
				firstDynamic = newActorList.size();
			if (UActor* actor = Actors[i])
			{
				actor->Index = (int)newActorList.size();
				newActorList.push_back(actor);
			}
		}
		FirstDynamicActor = FirstDynamicActor < Actors.size() ? firstDynamic : newActorList.size();
		Actors.swap(newActorList);
		ActorsHaveHoles = false;
		ActorsVersion++;
	}

	// The mark flips after the actors' tick, as the original's: the pass
	// skips no actor for its own mark (TickDeusEx).
	ticked = !ticked;

	// The original's last step of a level tick.
	CleanupDestroyed(false);
	Lockstep::EndLevel(this, engine->Level == this);
}

float ULevel::GatherTick(float elapsed)
{
	if (!tickGatherBegun)
	{
		tickGatherBegun = true;
		return elapsed;
	}
	tickGathered += elapsed;
	if (tickGathered < 0.001f)
		return 0.0f;
	float tick = tickGathered;
	tickGathered = 0.0f;
	return tick;
}

// Deus Ex's tick of the level's actors, as the original's ULevel::Tick
// (dx-reverse-info engine-dll.md, a level's tick): every pass from the first
// dynamic actor, the static ones never ticked.
void ULevel::TickDeusEx(float elapsed, bool gamePaused)
{
	// The actors' tick, the paused one too, timed for STAT GLOBAL's Actor up
	// to the event manager's tick, as the original's (0x103a54df-0x103a5922)
	std::optional<StatClock> actorClock(std::in_place, Stats.Actor);
	ownerWait.clear();
	fullTick = !gamePaused && !engine->LevelInfo->bPlayersOnly();

	// Paused: the input of each player pawn with a Player, and any other
	// actor with bAlwaysTick -- a player pawn with none among them -- ticked,
	// as the original's (ULevel::Tick, Engine.dll 0x103a57b8-0x103a58c2).
	if (gamePaused)
	{
		for (size_t i = FirstDynamicActor; i < Actors.size(); i++)
		{
			UActor* actor = Actors[i];
			auto playerPawn = UObject::TryCast<UPlayerPawn>(actor);
			if (playerPawn && playerPawn->Player())
				playerPawn->PausedInput(elapsed);
			else if (actor && actor->bAlwaysTick())
				TickActorDeusEx(elapsed, actor);
		}
		ownerWait.clear();
		return;
	}

	// DXEngine's own: with bPlayersOnly, the players and the actors with
	// bAlwaysTick.
	if (engine->LevelInfo->bPlayersOnly())
	{
		for (size_t i = FirstDynamicActor; i < Actors.size(); i++)
		{
			UActor* actor = Actors[i];
			if (actor && (UObject::TryCast<UPlayerPawn>(actor) || actor->bAlwaysTick()))
				TickActorDeusEx(elapsed, actor);
		}
		ownerWait.clear();
		return;
	}

	// Each dynamic actor's distance to the local player, before any ticks, in
	// single player; HX's game engine's own (HXGameEngine::SetDistances).
	if (HXGameEngine::Active())
	{
		HXGameEngine::SetDistances(this);
	}
	else if (engine->LevelInfo->NetMode() == NM_Standalone)
	{
		UPlayerPawn* player = engine->viewport ? UObject::TryCast<UPlayerPawn>(engine->viewport->Actor()) : nullptr;
		if (player && player->Player())
		{
			vec3 at = player->Location();
			for (size_t i = FirstDynamicActor; i < Actors.size(); i++)
			{
				if (UActor* actor = Actors[i])
					actor->DistanceFromPlayer() = X87::Length(dvec3(actor->Location()) - dvec3(at));
			}
		}
	}

	// Each dynamic actor's tick, in the list's order as it grows: one spawned
	// in the pass is ticked in it. One whose owner has not ticked waits; the
	// waiting are ticked after the pass, the last to wait first, again until
	// a round ticks none.
	bool progress = false;
	for (size_t i = FirstDynamicActor; i < Actors.size(); i++)
	{
		if (UActor* actor = Actors[i])
			progress = TickActorDeusEx(elapsed, actor) || progress;
	}
	while (!ownerWait.empty() && progress)
	{
		Array<UActor*> waiting;
		waiting.swap(ownerWait);
		progress = false;
		for (size_t i = waiting.size(); i-- > 0;)
		{
			if (waiting[i]->bTicked() != ticked)
				progress = TickActorDeusEx(elapsed, waiting[i]) || progress;
		}
	}
	ownerWait.clear();
	actorClock.reset();

	// The level's own AI event manager is ticked after the actors, on a full
	// tick with the level not paused, as the original's ULevel::Tick ticks
	// any level's (Engine.dll 0x103a598d-0x103a5a2b).
	ULevelInfo* info = Actors.empty() ? nullptr : UObject::TryCast<ULevelInfo>(Actors[0]);
	if (info && info->Pauser().empty())
	{
		if (UEventManager* manager = UEventManager::Get(this))
			manager->Tick();
	}
}

// One actor's tick in Deus Ex's level tick: whether it counted as ticked (in
// stasis too), not waiting for its owner. Its class's tick starts with
// UActor::StartTick, which says how it went (TickStarted). One destroyed before
// its turn in the second pass is ticked all the same, as the original's second
// pass asks no bDeleteMe (0x103a56e9): an item a conversation spawned and
// destroyed falls that tick, what it meets told by EncroachedBy. The list's
// own pass finds no destroyed actor, its slot None.
bool ULevel::TickActorDeusEx(float elapsed, UActor* actor)
{
	lastStart = TickStart::Ticked;
	if (Lockstep::On)
	{
		unsigned int kept = Lockstep::BeginActor(actor);
		actor->Tick(elapsed);
		Lockstep::EndActor(actor, kept);
	}
	else
	{
		actor->Tick(elapsed);
	}
	if (lastStart == TickStart::Waiting)
		return false;
	// The life span runs out in the actor's own tick (UActor::Tick)
	return true;
}

void ULevel::TickStarted(UActor* actor, TickStart start)
{
	lastStart = start;
	if (start == TickStart::Waiting)
		ownerWait.push_back(actor);
}

// An actor spawned in the level's tick joins those the second pass ticks if the
// list's own has not, as the original's SpawnActor adds it (0x10394f60)
void ULevel::SpawnedInTick(UActor* actor)
{
	if (inTick)
		ownerWait.push_back(actor);
}

void ULevel::SortActors()
{
	ActorsSorted++;
	Array<UActor*> sorted;
	sorted.reserve(Actors.size());
	for (size_t i = 0; i < Actors.size() && i < 2; i++)
		sorted.push_back(Actors[i]);
	for (size_t i = 2; i < Actors.size(); i++)
	{
		if (Actors[i] && Actors[i]->bStatic())
			sorted.push_back(Actors[i]);
	}
	FirstDynamicActor = sorted.size();
	for (size_t i = 2; i < Actors.size(); i++)
	{
		if (Actors[i] && !Actors[i]->bStatic())
			sorted.push_back(Actors[i]);
	}

	ActorsHaveHoles = false;
	for (size_t i = 0; i < sorted.size(); i++)
	{
		if (sorted[i])
			sorted[i]->Index = (int)i;
		else
			ActorsHaveHoles = true;
	}
	Actors.swap(sorted);
	ActorsVersion++;
}

void ULevel::Mark(GCMarker& marker)
{
	ULevelBase::Mark(marker);
	marker.SetField("ReachSpecs");
	for (LevelReachSpec& spec : ReachSpecs)
	{
		marker.Mark(spec.startActor);
		marker.Mark(spec.endActor);
	}
	marker.SetField("Model");
	marker.Mark(Model);
	// The destroyed actors waiting to be let go, each linked to the next by
	// its Deleted: kept until CleanupDestroyed, as the original's level keeps
	// its FirstDeleted.
	marker.SetField("FirstDeleted");
	marker.MarkConst(FirstDeleted);
	Collision.Mark(marker);
}

// The windows of the viewport's player's root, and their children's
static void ForEachWindow(UWindow* window, const std::function<void(UWindow*)>& visit)
{
	for (; window; window = window->nextSibling())
	{
		visit(window);
		ForEachWindow(window->firstChild(), visit);
	}
}

static URootWindow* ViewportRootWindow()
{
	UPlayerPawnExt* player = engine->viewport ? UObject::TryCast<UPlayerPawnExt>(engine->viewport->Actor()) : nullptr;
	return player ? UObject::TryCast<URootWindow>(player->RootWindow()) : nullptr;
}

void ULevel::CleanupDestroyed(bool force)
{
	// HX's game engine's own (UHXGameEngine::CleanupDestroyed, HX.dll
	// 0x10046710): each frame at most four actors, the newest destroyed
	// first, every reference to them in the level's actors and the
	// viewport's window tree made None; forced, every destroyed actor's
	if (HXGameEngine::Active() && FirstDeleted)
	{
		UEventManager* manager = UEventManager::Get(this);
		UObject* taken[4] = {};
		int count = 0;
		if (force)
		{
			for (UActor* actor : Actors)
			{
				if (actor && actor->PropertyData.Class && actor->PropertyData.Data)
					actor->PropertyData.Class->CleanupDestroyed(actor->PropertyData.Data);
			}
			if (URootWindow* root = ViewportRootWindow())
			{
				ForEachWindow(root, [](UWindow* window) {
					if (window->PropertyData.Class && window->PropertyData.Data)
						window->PropertyData.Class->CleanupDestroyed(window->PropertyData.Data);
				});
			}
		}
		while (FirstDeleted && (force || count < 4))
		{
			UActor* actor = FirstDeleted;
			FirstDeleted = actor->Deleted();
			actor->Deleted() = nullptr;
			DeletedCount = std::max(DeletedCount - 1, 0);
			if (!force)
				taken[count++] = actor;
			if (manager)
				manager->ActorDestroyed(actor);
			if (UDecal* decal = UObject::TryCast<UDecal>(actor))
				decal->DetachDecal();
			actor->Flags |= ObjectFlags::EliminateObject;
			engine->GarbageDestroyedBacklog++;
		}
		if (count > 0)
		{
			for (UActor* actor : Actors)
			{
				if (actor && actor->PropertyData.Class && actor->PropertyData.Data)
					actor->PropertyData.Class->ClearReferences(actor->PropertyData.Data, taken, count);
			}
			if (URootWindow* root = ViewportRootWindow())
			{
				ForEachWindow(root, [&](UWindow* window) {
					if (window->PropertyData.Class && window->PropertyData.Data)
						window->PropertyData.Class->ClearReferences(window->PropertyData.Data, taken, count);
				});
			}
		}
		if (engine->GarbageDestroyedBacklog >= Engine::GarbageDestroyedThreshold)
			engine->RequestGarbageCollection("destroyed actors");
		return;
	}

	if (!FirstDeleted || (!force && DeletedCount < 128))
		return;

	for (UActor* actor : Actors)
	{
		if (actor && actor->PropertyData.Class && actor->PropertyData.Data)
			actor->PropertyData.Class->CleanupDestroyed(actor->PropertyData.Data);
	}

	UEventManager* manager = UEventManager::Get(this);
	while (UActor* actor = FirstDeleted)
	{
		FirstDeleted = actor->Deleted();
		actor->Deleted() = nullptr;
		if (manager)
			manager->ActorDestroyed(actor);
		// A decal attached again after its Destroyed stays on its surfaces
		// until here; the original's then points at the freed decal.
		if (UDecal* decal = UObject::TryCast<UDecal>(actor))
			decal->DetachDecal();
		// The original deletes it here; DXEngine frees it at the next
		// collection, which makes every other reference to it None (a
		// window's, a conversation's): one deleted now would leave those
		// pointing at freed memory. Its name is free from here, as the
		// original's: the next of its class may bear it.
		actor->ReleaseName();
		actor->Flags |= ObjectFlags::EliminateObject;
		engine->GarbageDestroyedBacklog++;
	}
	DeletedCount = 0;

	if (engine->GarbageDestroyedBacklog >= Engine::GarbageDestroyedThreshold)
		engine->RequestGarbageCollection("destroyed actors");
}
