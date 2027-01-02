
#include "Precomp.h"
#include "UTNM.h"
#include "Engine.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/Properties/UIntProperty.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"

TNMHooks& TNMHooks::Get()
{
	static TNMHooks hooks;
	return hooks;
}

int TNMHooks::PlayerUIScale() const
{
	if (!UIScale || !engine->viewport || !engine->viewport->Actor())
		return 0;
	UPlayerPawn* player = engine->viewport->Actor();
	// Looked up once for each class of player
	static UClass* cls = nullptr;
	static bool has = false;
	static PropertyDataOffset offset;
	if (cls != player->Class)
	{
		cls = player->Class;
		UProperty* prop = cls->GetProperty("CustomUIScale");
		has = UObject::TryCast<UIntProperty>(prop) != nullptr;
		if (has)
			offset = cls->GetPropertyDataOffset("CustomUIScale");
	}
	return has ? std::max(player->Value<int>(offset), 1) : 0;
}
