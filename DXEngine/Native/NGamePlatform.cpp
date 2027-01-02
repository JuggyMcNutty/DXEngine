
#include "Precomp.h"
#include "NGamePlatform.h"
#include "VM/NativeFunc.h"
#include "Engine.h"
#include "Packages/EngineI/UGamePlatform.h"
#include <algorithm>
#include <limits>

void NGamePlatform::RegisterFunctions()
{
	RegisterVMNativeFunc_1("GamePlatform", "Instance", &NGamePlatform::Instance, 1350);
	RegisterVMNativeFunc_1("GamePlatform", "Ready", &NGamePlatform::Ready, 1351);
	RegisterVMNativeFunc_0("GamePlatform", "Store", &NGamePlatform::Store, 1352);
	RegisterVMNativeFunc_0("GamePlatform", "ResetAll", &NGamePlatform::ResetAll, 1353);
	RegisterVMNativeFunc_1("GamePlatform", "SupportsUser", &NGamePlatform::SupportsUser, 1355);
	RegisterVMNativeFunc_1("GamePlatform", "SupportsAchievements", &NGamePlatform::SupportsAchievements, 1356);
	RegisterVMNativeFunc_1("GamePlatform", "SupportsStats", &NGamePlatform::SupportsStats, 1357);
	RegisterVMNativeFunc_1("GamePlatform", "UserName", &NGamePlatform::UserName, 1360);
	RegisterVMNativeFunc_1("GamePlatform", "UserState", &NGamePlatform::UserState, 1361);
	RegisterVMNativeFunc_2("GamePlatform", "SetPlayerActionLocation", &NGamePlatform::SetPlayerActionLocation, 1362);
	RegisterVMNativeFunc_2("GamePlatform", "ClearPlayerActionLocation", &NGamePlatform::ClearPlayerActionLocation, 1363);
	RegisterVMNativeFunc_2("GamePlatform", "GetFriendRelationship", &NGamePlatform::GetFriendRelationship, 1364);
	RegisterVMNativeFunc_1("GamePlatform", "AchievementUnlock", &NGamePlatform::AchievementUnlock, 1370);
	RegisterVMNativeFunc_2("GamePlatform", "AchievementQuery", &NGamePlatform::AchievementQuery, 1371);
	RegisterVMNativeFunc_1("GamePlatform", "AchievementClear", &NGamePlatform::AchievementClear, 1372);
	RegisterVMNativeFunc_3("GamePlatform", "AchievementIndicateProgress", &NGamePlatform::AchievementIndicateProgress, 1373);
	RegisterVMNativeFunc_3("GamePlatform", "GetAchievementDisplayAttribute", &NGamePlatform::GetAchievementDisplayAttribute, 1374);
	RegisterVMNativeFunc_2("GamePlatform", "GetAchievementIcon", &NGamePlatform::GetAchievementIcon, 1375);
	RegisterVMNativeFunc_2("GamePlatform", "StatsStoreInt", &NGamePlatform::StatsStoreInt, 1380);
	RegisterVMNativeFunc_2("GamePlatform", "StatsStoreFloat", &NGamePlatform::StatsStoreFloat, 1381);
	RegisterVMNativeFunc_2("GamePlatform", "StatsQueryInt", &NGamePlatform::StatsQueryInt, 1382);
	RegisterVMNativeFunc_2("GamePlatform", "StatsQueryFloat", &NGamePlatform::StatsQueryFloat, 1383);
	// Every player's total, Steam's alone: the player's own here, by choice
	RegisterVMNativeFunc_2("GamePlatform", "StatsQueryGlobalInt", &NGamePlatform::StatsQueryInt, 1384);
	RegisterVMNativeFunc_2("GamePlatform", "StatsQueryGlobalFloat", &NGamePlatform::StatsQueryFloat, 1385);
	RegisterVMNativeFunc_1("GamePlatform", "StatsRequestGlobal", &NGamePlatform::StatsRequestGlobal, 1386);
}

void NGamePlatform::Instance(UObject* Self, UObject*& ReturnValue)
{
	ReturnValue = engine->gamePlatform;
}

void NGamePlatform::Ready(UObject* Self, BitfieldBool& ReturnValue)
{
	ReturnValue = true;
}

void NGamePlatform::Store(UObject* Self)
{
	UObject::Cast<UGamePlatform>(Self)->Store();
}

void NGamePlatform::ResetAll(UObject* Self)
{
	UObject::Cast<UGamePlatform>(Self)->ResetAll();
}

// No account: the scripts then keep the player's own name
void NGamePlatform::SupportsUser(UObject* Self, BitfieldBool& ReturnValue)
{
	ReturnValue = false;
}

void NGamePlatform::SupportsAchievements(UObject* Self, BitfieldBool& ReturnValue)
{
	ReturnValue = true;
}

void NGamePlatform::SupportsStats(UObject* Self, BitfieldBool& ReturnValue)
{
	ReturnValue = true;
}

// EngineI.dll's own answer, for a platform with no user (0x10001a00)
void NGamePlatform::UserName(UObject* Self, std::string& ReturnValue)
{
	ReturnValue = "Pink Fluffy Unicorn";
}

void NGamePlatform::UserState(UObject* Self, uint8_t& ReturnValue)
{
	ReturnValue = 0;
}

// What the player's friends see on Steam: nobody here
void NGamePlatform::SetPlayerActionLocation(UObject* Self, const std::string& Key, const std::string& Value)
{
}

void NGamePlatform::ClearPlayerActionLocation(UObject* Self, const std::string& Key, const std::string& Value)
{
}

void NGamePlatform::GetFriendRelationship(UObject* Self, int FriendId, uint8_t& ReturnValue)
{
	ReturnValue = 0;
}

void NGamePlatform::AchievementUnlock(UObject* Self, const std::string& Achievement)
{
	UObject::Cast<UGamePlatform>(Self)->AchievementUnlock(Achievement);
}

void NGamePlatform::AchievementQuery(UObject* Self, const std::string& Achievement, BitfieldBool& ReturnValue)
{
	ReturnValue = UObject::Cast<UGamePlatform>(Self)->AchievementQuery(Achievement);
}

void NGamePlatform::AchievementClear(UObject* Self, const std::string& Achievement)
{
	UObject::Cast<UGamePlatform>(Self)->AchievementClear(Achievement);
}

// Steam's overlay's note alone
void NGamePlatform::AchievementIndicateProgress(UObject* Self, const std::string& Achievement, int Current, int Max)
{
}

// Steam's own texts, which no file of the mod's has: empty, as SteamDrv.dll's
// for an achievement Steam does not know
void NGamePlatform::GetAchievementDisplayAttribute(UObject* Self, const std::string& Achievement, const std::string& Attribute, std::string& ReturnValue)
{
	ReturnValue.clear();
}

void NGamePlatform::GetAchievementIcon(UObject* Self, const std::string& Achievement, UObject*& ReturnValue)
{
	ReturnValue = nullptr;
}

void NGamePlatform::StatsStoreInt(UObject* Self, const std::string& Stat, int Value)
{
	UObject::Cast<UGamePlatform>(Self)->StatStore(Stat, Value);
}

void NGamePlatform::StatsStoreFloat(UObject* Self, const std::string& Stat, float Value)
{
	UObject::Cast<UGamePlatform>(Self)->StatStore(Stat, Value);
}

void NGamePlatform::StatsQueryInt(UObject* Self, const std::string& Stat, int& ReturnValue)
{
	double value = UObject::Cast<UGamePlatform>(Self)->StatQuery(Stat);
	ReturnValue = (int)std::clamp(value, (double)std::numeric_limits<int>::min(), (double)std::numeric_limits<int>::max());
}

void NGamePlatform::StatsQueryFloat(UObject* Self, const std::string& Stat, float& ReturnValue)
{
	ReturnValue = (float)UObject::Cast<UGamePlatform>(Self)->StatQuery(Stat);
}

void NGamePlatform::StatsRequestGlobal(UObject* Self, int Days)
{
}
