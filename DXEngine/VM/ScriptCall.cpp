
#include "Precomp.h"
#include "Lockstep.h"
#include "ScriptCall.h"
#include "Frame.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/UFunction.h"
#include "Utils/StatClock.h"
#include <unordered_map>

NameString ToNameString(EventName name)
{
	static const NameString names[] =
	{
		// Probe names:
		"Spawned",      "Destroyed",       "GainedChild",     "LostChild",
		"Probe4",       "Probe5",          "Trigger",         "UnTrigger",
		"Timer",        "HitWall",         "Falling",         "Landed",
		"ZoneChange",   "Touch",           "UnTouch",         "Bump",
		"BeginState",   "EndState",        "BaseChange",      "Attach",
		"Detach",       "ActorEntered",    "ActorLeaving",    "KillCredit",
		"AnimEnd",      "EndedRotation",   "InterpolateEnd",  "EncroachingOn",
		"EncroachedBy", "FootZoneChange",  "HeadZoneChange",  "PainTimer",
		"SpeechTimer",  "MayFall",         "Probe34",         "Die",
		"Tick",         "PlayerTick",      "Expired",         "Probe39",
		"SeePlayer",    "EnemyNotVisible", "HearNoise",       "UpdateEyeHeight",
		"SeeMonster",   "SeeFriend",       "SpecialHandling", "BotDesireability",
		"Probe48",      "Probe49",         "Probe50",         "Probe51",
		"Probe52",      "Probe53",         "Probe54",         "Probe55",
		"Probe56",      "Probe57",         "Probe58",         "Probe59",
		"Probe60",      "Probe61",         "Probe62",         "All",

		// Other events:
		"PlayerCalcView", "Resolved", "ResolveFailed", "PreBeginPlay",
		"BeginPlay", "PostBeginPlay", "SetInitialState", "SpawnNotification",
		"PostTouch", "FellOutOfWorld", "UpdateTactics", "PlayerInput",
		"Reset", "PreRender", "RenderOverlays", "PostRender",
		"NotifyLevelChange", "InitGame", "PreLogin", "Login",
		"Possess", "TravelPreAccept", "AcceptInventory", "TravelPostAccept",
		"PostLogin", "KeyType", "KeyEvent", "BumpWall"
	};
	return names[(int)name];
}

// This is so nasty. Maybe we should just put the probe names at the top of the name index table?
static std::unordered_map<int, EventName> CreateLookup()
{
	std::unordered_map<int, EventName> lookup;
	for (int i = 0; i < (int)EventName::MaxEventNameValue; i++)
	{
		EventName name = (EventName)i;
		lookup[ToNameString(name).GetCompareIndex()] = name;
	}
	return lookup;
}

bool NameStringToEventName(const NameString& name, EventName& eventName)
{
	static std::unordered_map<int, EventName> lookup = CreateLookup();
	auto it = lookup.find(name.GetCompareIndex());
	if (it == lookup.end())
		return false;
	eventName = it->second;
	return true;
}

double ScriptStatTime = 0.0;
int ScriptStatDepth = 0;

// An event run from the engine, its time summed while it is the outermost
// one, as the original's ProcessEvent clocks the script for STAT GLOBAL's
// Script (Core.dll 0x1013f880-0x1013f9b0)
namespace
{
	struct ScriptStatScope
	{
		bool Outermost = ScriptStatDepth++ == 0;
		std::chrono::steady_clock::time_point Start = Outermost ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
		~ScriptStatScope()
		{
			if (Outermost)
				ScriptStatTime += std::chrono::duration<double>(std::chrono::steady_clock::now() - Start).count();
			ScriptStatDepth--;
		}
	};
}

// The event's function, where the object takes the event now: enabled,
// an actor's level begun and the actor not being destroyed
template<typename Name>
static UFunction* TakenEvent(UObject* Context, const Name& name, const NameString& functionName)
{
	if (!Context->IsEventEnabled(name))
		return nullptr;

	if (auto actor = UObject::TryCast<UActor>(Context))
	{
		if (!actor->Level()->bBegunPlay() || actor->bDeleteMe())
			return nullptr;
	}

	UFunction* found = FindEventFunction(Context, functionName);
	if (found && Lockstep::On)
		Lockstep::Event(Context, functionName.ToString());
	return found;
}

static ExpressionValue CallTaken(UFunction* func, UObject* Context, std::initializer_list<ExpressionValue> args)
{
	if (Lockstep::On && func->Name == "SupportActor" && args.size() >= 1)
	{
		UObject* stands = args.begin()[0].ToObject();
		Lockstep::Note(Context, "supports %s", stands ? stands->Name.ToString().c_str() : "None");
	}
	if (Lockstep::On && func->Name == "EncroachedBy" && args.size() >= 1)
	{
		UObject* by = args.begin()[0].ToObject();
		Lockstep::Note(Context, "encroached by %s", by ? by->Name.ToString().c_str() : "None");
	}
	if (Lockstep::On && func->Name == "ClientHearSound" && args.size() >= 3)
	{
		UObject* from = args.begin()[0].ToObject();
		UObject* sound = args.begin()[2].ToObject();
		Lockstep::Note(Context, "hears %s from %s", sound ? sound->Name.ToString().c_str() : "None", from ? from->Name.ToString().c_str() : "None");
	}
	ScriptStatScope scope;
	CallArguments callArgs(CallArguments::Room(func, args.size()));
	for (const ExpressionValue& arg : args)
		callArgs.push_back(ExpressionValue(arg));
	return Frame::Call(func, Context, callArgs);
}

ExpressionValue CallEvent(UObject* Context, EventName eventname, std::initializer_list<ExpressionValue> args)
{
	UFunction* func = TakenEvent(Context, eventname, ToNameString(eventname));
	return func ? CallTaken(func, Context, args) : ExpressionValue::NothingValue();
}

ExpressionValue CallEvent(UObject* Context, const NameString& name, std::initializer_list<ExpressionValue> args)
{
	UFunction* func = TakenEvent(Context, name, name);
	return func ? CallTaken(func, Context, args) : ExpressionValue::NothingValue();
}

ExpressionValue CallEvent(UObject* Context, EventName eventname, Array<ExpressionValue> args)
{
	UFunction* func = TakenEvent(Context, eventname, ToNameString(eventname));
	if (!func)
		return ExpressionValue::NothingValue();
	ScriptStatScope scope;
	return Frame::Call(func, Context, std::move(args));
}

ExpressionValue CallEvent(UObject* Context, const NameString& name, Array<ExpressionValue> args)
{
	UFunction* func = TakenEvent(Context, name, name);
	if (!func)
		return ExpressionValue::NothingValue();
	ScriptStatScope scope;
	return Frame::Call(func, Context, std::move(args));
}

UFunction* FindEventFunction(UObject* Context, const NameString& name)
{
	return FindScriptFunction(Context->Class, Context->StateFrame ? Context->StateFrame->State : nullptr, name);
}

// The state frame's own node and the states above it, then the class's, as the
// original's FindObjectField walks them (Core.dll 0x10150b50; core-dll.md,
// virtual calls): the node, not the class's state of its name
static UFunction* SearchScriptFunction(UClass* contextClass, UStruct* stateNode, const NameString& name)
{
	for (UStruct* s = stateNode; s; s = s->BaseStruct)
	{
		UState* state = UObject::TryCast<UState>(s);
		if (!state)
			break;
		if (UFunction* func = state->GetFunction(name))
			return func;
	}
	for (UClass* cls = contextClass; cls != nullptr; cls = static_cast<UClass*>(cls->BaseStruct))
	{
		if (UFunction* func = cls->GetFunction(name))
			return func;
	}
	return nullptr;
}

UFunction* FindScriptFunction(UClass* cls, UStruct* stateNode, const NameString& name)
{
	// The search walks the class hierarchy's maps, and the answer depends only
	// on the class, the state and the name, none of which change once loaded.
	// Misses are kept too: an event a class does not have is asked for often.
	// The state by a number of its own, never given to another.
	static uint32_t numbers = 0;
	if (stateNode && stateNode->LookupNumber == 0)
		stateNode->LookupNumber = ++numbers;
	uint64_t key = ((uint64_t)(stateNode ? stateNode->LookupNumber : 0) << 32) | (uint32_t)name.GetCompareIndex();
	auto it = cls->VirtualFunctionCache.find(key);
	if (it != cls->VirtualFunctionCache.end())
		return it->second;
	UFunction* func = SearchScriptFunction(cls, stateNode, name);
	if (!name.IsCollectable())
		cls->VirtualFunctionCache[key] = func;
	return func;
}
