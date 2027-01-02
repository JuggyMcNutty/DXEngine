
#include "Precomp.h"
#include "UActor.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Decoration/UDecoration.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Inventory/UInventory.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Utils/Logger.h"
#include "Engine.h"
#include "VM/ScriptCall.h"

void UActor::InitBase()
{
	// The original's LoadMap base pass (Engine.dll 0x1038c1f0): an actor with
	// an AttachTag stands on the first actor of that tag in the list, itself
	// among them, which SetBase refuses as it refuses any loop (0x10369c80):
	// Hotel Carone's barrels ride the truck that tips (bugs.md PHYS.40), where
	// the tagged actors were based on it, each of them, its mover on a
	// falling barrel pushing it without end
	NameString attachTag = AttachTag();
	if (!attachTag.IsNone())
	{
		for (UActor* levelActor : XLevel()->Actors)
		{
			if (levelActor && levelActor->Tag() == attachTag)
			{
				SetBase(levelActor, false);
				break;
			}
		}
		return;
	}

	// One the level supports keeps no base
	if (!ActorBase())
	{
		FindRestingBase();
		if (ActorBase() == Level())
			SetBase(nullptr, false);
	}
}

void UActor::FindRestingBase()
{
	// The original's LoadMap base pass (Engine.dll 0x1038c1f0), and its
	// SpawnActor's for a new actor (0x1039569c), which then keeps the level
	// for its base where the map's own actors do not: a decoration,
	// inventory item or pawn with no base, colliding with the world and at
	// rest (PHYS_None or PHYS_Rotating), finds its base by FindBase, a box of
	// its size traced 8 units down, movers and actors included, the floor's
	// SupportActor asked. (The first
	// actor it overlapped was taken, in heap order, itself among them: an
	// item on a lift did not ride it, stacked crates stood on nothing.)
	bool isDecorationInventoryOrPawn = UObject::TryCast<UDecoration>(this) || UObject::TryCast<UInventory>(this) || UObject::TryCast<UPawn>(this);
	if (isDecorationInventoryOrPawn && !ActorBase() && bCollideWorld() && (Physics() == PHYS_None || Physics() == PHYS_Rotating))
		FindBase();
}

void UActor::AddBasedActor(UActor* actor)
{
	if (actor)
		BasedActors.push_back(actor);
}

void UActor::RemoveBasedActor(UActor* actor)
{
	if (!actor)
		return;

	auto it = BasedActors.begin();

	while (it != BasedActors.end())
	{
		if (*it == actor)
		{
			BasedActors.erase(it);
			return;
		}
		it++;
	}
}

void UActor::SetBase(UActor* newBase, bool sendBaseChangeEvent)
{
	if (ActorBase() != newBase)
	{
		if (this->IsBasedOn(newBase))
			return; // don't allow any cycles in the tree

		if (ActorBase() && ActorBase() != Level())
		{
			ActorBase()->RemoveBasedActor(this);
			ActorBase()->StandingCount() = (uint8_t)std::min<size_t>(ActorBase()->BasedActors.size(), 0xff);
			CallEvent(ActorBase(), EventName::Detach, { ExpressionValue::ObjectValue(this) });
		}

		ActorBase() = newBase;

		if (ActorBase() && ActorBase() != Level())
		{
			ActorBase()->AddBasedActor(this);
			ActorBase()->StandingCount() = (uint8_t)std::min<size_t>(ActorBase()->BasedActors.size(), 0xff);
			// Note: in the unlikely case of an actor having > 255 bases, StandingCount() won't be an accurate number.
			CallEvent(ActorBase(), EventName::Attach, { ExpressionValue::ObjectValue(this) });
		}

		if (sendBaseChangeEvent)
			CallEvent(this, EventName::BaseChange);
	}
}

void UActor::RelinkBasedActor()
{
	if (ActorBase() && ActorBase() != Level())
	{
		ActorBase()->AddBasedActor(this);
		ActorBase()->StandingCount() = (uint8_t)std::min<size_t>(ActorBase()->BasedActors.size(), 0xff);
	}
}

bool UActor::IsBasedOn(UActor* other)
{
	for (UActor* cur = other; cur; cur = cur->ActorBase())
	{
		if (cur == this)
		{
			return true;
		}
	}
	return false;
}
