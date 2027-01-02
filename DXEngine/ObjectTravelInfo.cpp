
#include "Precomp.h"
#include "ObjectTravelInfo.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/Properties/UObjectProperty.h"
#include "Packages/Core/Properties/UStrProperty.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Engine.h"
#include "Package/PackageManager.h"

#include <string>
#include <sstream>
#include <algorithm>

// A value holding the text's separators -- '?' between objects, ';' between
// properties -- or the escape itself travels as %3F, %3B or %25, so a note
// or a goal's text travels whole. Any other '%' reads as it is.
static std::string EscapeTravelValue(const std::string& value)
{
	std::string result;
	for (char c : value)
	{
		if (c == '%')
			result += "%25";
		else if (c == '?')
			result += "%3F";
		else if (c == ';')
			result += "%3B";
		else
			result += c;
	}
	return result;
}

static std::string UnescapeTravelValue(const std::string& value)
{
	std::string result;
	for (size_t i = 0; i < value.size(); i++)
	{
		std::string code = value[i] == '%' ? value.substr(i + 1, 2) : std::string();
		if (code == "25" || code == "3F" || code == "3B")
		{
			result += code == "25" ? '%' : code == "3F" ? '?' : ';';
			i += 2;
		}
		else
		{
			result += value[i];
		}
	}
	return result;
}

// Whether the original's export writes the object (Engine.dll 0x10391740,
// its test at 0x103917fe): an object that is no actor always -- the flag
// base, a goal, a note, a key -- and an actor only with bTravel set. One
// without it is neither written nor walked: a travel property naming it
// writes nothing, so the new level keeps its own value there, and what
// only it names stays behind with it.
static bool IsActorProperty(UObjectProperty* property)
{
	for (UClass* cls = property->ObjectClass; cls; cls = static_cast<UClass*>(cls->BaseStruct))
	{
		if (cls->Name == NameString("Actor"))
			return true;
	}
	return false;
}

static bool IsTravelled(UObject* object)
{
	UActor* actor = UObject::TryCast<UActor>(object);
	return !actor || actor->bTravel();
}

std::string ActorTravelInfo::Create(UPlayerPawn* pawn, bool transferItems, bool actorPropertiesOnly)
{
	// Collect all actors we need to travel and give them a name each

	std::map<UObject*, std::string> travelObjectNames;
	Array<UObject*> processList;

	if (pawn && IsTravelled(pawn))
	{
		travelObjectNames[pawn] = "player";
		processList.push_back(pawn);
	}

	if (transferItems)
	{
		for (size_t i = 0; i < processList.size(); i++)
		{
			UObject* cur = processList[i];
			for (UProperty* property : cur->GetAllTravelProperties())
			{
				if (auto objProperty = UObject::TryCast<UObjectProperty>(property))
				{
					// HX's export (HX.dll 0x100460e0) follows a property only
					// of a class of actors: the flag base, goals, notes and
					// keys stay behind
					if (actorPropertiesOnly && !IsActorProperty(objProperty))
						continue;
					void* data = cur->GetProperty(objProperty);
					for (size_t dim = 0; dim < (size_t)objProperty->ArrayDimension; dim++)
					{
						// A destroyed actor stays behind, by choice, where the
						// original's export (Engine.dll 0x10391740) writes it as
						// any and it is made anew: there a new game begun with a
						// weapon drawn brings back the weapon StartNewGame's
						// ResetPlayer destroyed, still the player's LastinHand,
						// beside the new game's (docs/NATIVES.md, saving, loading
						// and travel)
						UObject* value = *static_cast<UObject**>(objProperty->GetElement(data, dim));
						if (value && !value->IsPendingKill() && IsTravelled(value) && travelObjectNames.find(value) == travelObjectNames.end())
						{
							std::string name = "item" + std::to_string(processList.size());
							travelObjectNames[value] = name;
							processList.push_back(value);
						}
					}
				}
			}
		}
	}

	// Save each travel object
	Array<TravelObject> objectTravelInfo;
	for (UObject* object : processList)
	{
		objectTravelInfo.emplace_back(CreateObject(object, travelObjectNames[object], travelObjectNames));
	}
	return ToString(objectTravelInfo);
}

std::string ActorTravelInfo::ToString(const Array<TravelObject>& travelActors)
{
	// Example:
	// ClassName#player:prop1=value1;prop2=value2;prop3=value3...?ClassName#item1:prop1=value1;prop2=value2...

	std::string result;
	for (auto& object : travelActors)
	{
		result += object.ClassName + "#" + object.Name + ":";

		for (auto it = object.Properties.begin(); it != object.Properties.end(); it++)
		{
			result += it->first + "=" + EscapeTravelValue(it->second);

			if (it != --object.Properties.end())
				result += ";";
		}

		result += "?";
	}
	return result;
}

ActorTravelInfo::TravelObject ActorTravelInfo::CreateObject(UObject* travelObject, const std::string& name, const std::map<UObject*, std::string>& travelObjects)
{
	TravelObject info;
	info.ClassName = UObject::GetUClassFullName(travelObject).ToString();
	info.Name = name;
	// A value is written only where it differs from its class's default by
	// the property's compare, as the original's export writes it (Engine.dll
	// 0x10391894, its ExportText against the class's defaults, by Identical):
	// one left at its default, or a string apart from it in case alone,
	// arrives as the new object's spawn and events left it.
	UObject* defaults = travelObject->Class->GetDefaultObject<UObject>();
	for (UProperty* property : travelObject->GetAllTravelProperties())
	{
		void* defaultData = defaults->GetProperty(property);
		if (auto objProperty = UObject::TryCast<UObjectProperty>(property))
		{
			void* data = travelObject->GetProperty(objProperty);
			for (size_t dim = 0; dim < (size_t)objProperty->ArrayDimension; dim++)
			{
				if (objProperty->CompareElement(objProperty->GetElement(data, dim), objProperty->GetElement(defaultData, dim)))
					continue;
				UObject* value = *static_cast<UObject**>(objProperty->GetElement(data, dim));
				std::string name;
				if (value)
				{
					auto it = travelObjects.find(value);
					if (it != travelObjects.end())
						name = it->second;
				}
				else
				{
					// Seems we are not supposed to travel object properties set to None?
					//
					// For Deus Ex, AugmentationSystem can be set to none and then is reinitialized in PostBeginPlay.
					// Travel happens after PostBeginPlay, so if we set it back to None Deus Ex breaks.
					// name = "None";
				}
				if (!name.empty())
				{
					std::string key = property->Name.ToString();
					if (objProperty->ArrayDimension > 1)
						key += "[" + std::to_string(dim) + "]";
					info.Properties[key] = name;
				}
			}
		}
		else
		{
			// Every element of a static array, as the original's travel
			// carries it (a canister's two AddAugs, the inventory grid's
			// invSlots, the augmentation slots' AugLocs). A string as it
			// is: printed, it is quoted, and the quotes it came back with
			// were kept, one more pair each travel.
			bool isString = UObject::TryCast<UStrProperty>(property) != nullptr;
			void* data = travelObject->GetProperty(property);
			for (size_t dim = 0; dim < (size_t)property->ArrayDimension; dim++)
			{
				std::string key = property->Name.ToString();
				if (property->ArrayDimension > 1)
					key += "[" + std::to_string(dim) + "]";
				void* element = property->GetElement(data, dim);
				if (property->CompareElement(element, property->GetElement(defaultData, dim)))
					continue;
				info.Properties[key] = isString ? ScriptToUTF8(*static_cast<ScriptString*>(element)) : property->PrintValue(element);
			}
		}
	}
	return info;
}

Array<UObject*> ActorTravelInfo::Accept(UPlayerPawn* pawn, const std::string& travelInfo)
{
	Array<UObject*> acceptedObjects;
	Array<const TravelObject*> acceptedTravel;
	std::map<NameString, UObject*> nameToObject;

	Array<TravelObject> items = Parse(travelInfo);

	// Spawn the items
	for (const TravelObject& objInfo : items)
	{
		UObject* object = nullptr;
		if (objInfo.Name != "player")
		{
			UClass* cls = engine->packages->FindClass(objInfo.ClassName);

			UStruct* actorCls = cls;
			while (actorCls)
			{
				if (actorCls->Name == "Actor")
					break;
				actorCls = actorCls->BaseStruct;
			}

			if (actorCls)
			{
				// At the player's place whatever stands there, as the original's
				// SpawnPlayActor spawns them (bNoCollisionFail): FindSpot dropped
				// one whose cylinder did not fit; the player its owner, its
				// instigator none
				object = pawn->Spawn(cls, pawn, {}, {}, true, false, true);
			}
			else if (cls)
			{
				// In the level package, so a save keeps what travelled: the
				// flag base and its flags, the key list, the history. Held by
				// the player and named as the original's travel makes them
				// (JCDentonMale2.FlagBase4, JCDentonMale2.DeusExGoal1).
				object = pawn->package->NewObject(pawn->package->MakeUniqueObjectName(cls), cls, ObjectFlags::NoFlags);
				object->Outer() = pawn;
			}
			else
			{
				LogMessage("Warning: could not spawn travel object with class name: " + objInfo.ClassName);
			}
		}
		else
		{
			object = pawn;
		}

		if (object)
		{
			nameToObject[objInfo.Name] = object;
			acceptedObjects.push_back(object);
			acceptedTravel.push_back(&objInfo);
		}
	}

	// Set travel properties
	for (size_t i = 0, count = acceptedObjects.size(); i < count; i++)
	{
		const TravelObject& objInfo = *acceptedTravel[i];
		UObject* acceptedObject = acceptedObjects[i];

		for (UProperty* property : acceptedObject->GetAllTravelProperties())
		{
			// GetAllTravelProperties force-includes Inventory so Create() can walk the chain to
			// find what to carry. Outside Deus Ex it is not a real UE1 travel property (Actor.uc:
			// "var Inventory Inventory;", no travel keyword), and it must not be written back here:
			// UE1 rebuilds the chain in Inventory.TravelPreAccept -> GiveTo -> AddInventory, which
			// runs after this. Pre-linking it breaks scripts that ask whether the pawn already owns
			// an item - Translator.TravelPreAccept skips its Super call when
			// FindInventoryType(class) != None, and with the chain already wired it finds *itself*,
			// so it never gets BecomeItem()/GotoState('Idle2') and arrives as a visible world pickup
			// that no longer shows in the item list.
			if (property->Name == "Inventory" && !AllFlags(property->PropFlags, PropertyFlags::Travel))
				continue;

			if (auto objProperty = UObject::TryCast<UObjectProperty>(property))
			{
				void* data = acceptedObject->GetProperty(objProperty);
				for (size_t dim = 0; dim < (size_t)objProperty->ArrayDimension; dim++)
				{
					std::string key = property->Name.ToString();
					if (objProperty->ArrayDimension > 1)
						key += "[" + std::to_string(dim) + "]";
					auto vit = objInfo.Properties.find(key);
					if (vit == objInfo.Properties.end())
						continue;
					const std::string& value = vit->second;

					auto obj = static_cast<UObject**>(objProperty->GetElement(data, dim));
					if (value != "None")
					{
						auto nit = nameToObject.find(value);
						if (nit != nameToObject.end())
						{
							*obj = nit->second;
						}
						else
						{
							LogMessage("Warning: could not find travel object: " + value);
						}
					}
					else
					{
						*obj = nullptr;
					}
				}
			}
			else
			{
				void* data = acceptedObject->GetProperty(property);
				for (size_t dim = 0; dim < (size_t)property->ArrayDimension; dim++)
				{
					std::string key = property->Name.ToString();
					if (property->ArrayDimension > 1)
						key += "[" + std::to_string(dim) + "]";
					auto it = objInfo.Properties.find(key);
					if (it == objInfo.Properties.end())
						continue;
					property->SetValueFromString(property->GetElement(data, dim), it->second);
				}
			}
		}
	}

	// Important: we want the actor returned first, followed by inventory
	return acceptedObjects;
}

Array<ActorTravelInfo::TravelObject> ActorTravelInfo::Parse(const std::string& text)
{
	Array<TravelObject> result;

	std::stringstream textStream(text);

	std::string propertyString;

	while (getline(textStream, propertyString, '?'))
		result.push_back(ParseSingleObject(propertyString));

	return result;
}

ActorTravelInfo::TravelObject ActorTravelInfo::ParseSingleObject(const std::string& singleObjectText)
{
	auto colonPos = singleObjectText.find(':');

	if (colonPos == std::string::npos)
		Exception::Throw("No Class name found while parsing " + singleObjectText);

	std::string classNameAndType = singleObjectText.substr(0, colonPos);
	std::string properties = singleObjectText.substr(colonPos + 1);

	auto hashtagPos = classNameAndType.find('#');

	if (hashtagPos == std::string::npos)
		Exception::Throw("No # discriminator found while parsing " + singleObjectText);

	TravelObject result;

	std::string className = classNameAndType.substr(0, hashtagPos);

	result.ClassName = className;

	result.Name = classNameAndType.substr(hashtagPos + 1);

	std::stringstream propStream(properties);

	std::string readProperty;

	while (getline(propStream, readProperty, ';'))
	{
		auto equalsPos = readProperty.find('=');

		if (equalsPos == std::string::npos)
			Exception::Throw("No = found while parsing property text: " + readProperty);

		std::string propName = readProperty.substr(0, equalsPos);
		std::string propValue = readProperty.substr(equalsPos + 1);

		result.Properties[propName] = UnescapeTravelValue(propValue);
	}

	return result;
}
