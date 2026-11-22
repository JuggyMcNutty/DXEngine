
#include "Precomp.h"
#include "UDeusExPlayer.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Packages/DeusEx/UGameDirectory.h"
#include "Packages/ConSys/History/UConHistory.h"
#include "Packages/Extension/Flags/UFlagBase.h"
#include "Utils/Logger.h"
#include "dxe_version.h"
#include "OriginalCommandLine.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"

// The original's constructor (ADeusExPlayer, DeusEx.dll 0x10013e70), at a
// spawn and at a load alike: PlayerPawnExt's, then the cheats.
void UDeusExPlayer::InitNativeDefaults()
{
	UPlayerPawnExt::InitNativeDefaults();
	InitCheats();
}

// With -hax0r on the command line, the cheats on and logged for a pawn
// whose level is none or single player's (0x10014152-0x100141a7). Its level
// then is its class's default, none: the original's SpawnActor gives an actor
// its level after constructing it (Engine.dll 0x10394f60), and a load's comes
// with what the save holds, after. So every pawn made has them; the game's
// own scripts turn them off again in a net game (DeusExPlayer's
// PostBeginPlay off single player, a client's PostNetBeginPlay).
void UDeusExPlayer::InitCheats()
{
	if (!OriginalCommandLine::Get().Param("hax0r"))
		return;
	ULevelInfo* level = Level();
	if (level && level->NetMode() != NM_Standalone)
		return;
	bCheatsEnabled() = true;
	LogMessage("*** Cheats Enabled!  U R l337, d00D!  U r0X0r!");
}

void UDeusExPlayer::ConBindEvents()
{
	DeusExConBindEvents();
}

// Each named by MakeUniqueObjectName in the player's package, as the
// original's (DeusEx.dll execCreateLogObject 0x10014760: a new object with
// no name, NAME_None, which Core names DeusExLog0, DeusExLog1 ...): one
// fixed name made a saved level's exports of one name, which a loader folds
// into one object
UObject* UDeusExPlayer::CreateDataVaultImageNoteObject()
{
	auto cls = engine->packages->FindClass("DeusEx.DataVaultImageNote");
	return package->NewObject(package->MakeUniqueObjectName(cls), cls, ObjectFlags::NoFlags);
}

UObject* UDeusExPlayer::CreateDumpLocationObject()
{
	auto cls = engine->packages->FindClass("DeusEx.DumpLocation");
	return package->NewObject(package->MakeUniqueObjectName(cls), cls, ObjectFlags::NoFlags);
}

UObject* UDeusExPlayer::CreateGameDirectoryObject()
{
	// A new one each call, in the transient package, both as the original's;
	// the scripts CriticalDelete it after use.
	auto cls = engine->packages->FindClass("DeusEx.GameDirectory");
	return Cast<UDXGameDirectory>(engine->packages->GetTransientPackage()->NewObject("GameDirectory", cls, ObjectFlags::Transient));
}

UObject* UDeusExPlayer::CreateHistoryEvent()
{
	auto cls = engine->packages->FindClass("ConSys.ConHistoryEvent");
	return package->NewObject(package->MakeUniqueObjectName(cls), cls, ObjectFlags::NoFlags);
}

UObject* UDeusExPlayer::CreateHistoryObject()
{
	auto cls = engine->packages->FindClass("ConSys.ConHistory");
	return Cast<UConHistory>(package->NewObject(package->MakeUniqueObjectName(cls), cls, ObjectFlags::NoFlags));
}

UObject* UDeusExPlayer::CreateLogObject()
{
	auto cls = engine->packages->FindClass("DeusEx.DeusExLog");
	return package->NewObject(package->MakeUniqueObjectName(cls), cls, ObjectFlags::NoFlags);
}

void UDeusExPlayer::DeleteSaveGameFiles(std::optional<std::string> saveDirectory)
{
	engine->DeleteSaveGameFiles(saveDirectory.value_or(""));
}

std::string UDeusExPlayer::GetDeusExVersion()
{
	// The game's version and the engine's commit, which every build stamps
	// (cmake/version.cmake): the main menu shows it at its bottom right.
	return "1.112fm DXEngine " DXE_VERSION;
}

void UDeusExPlayer::SaveGame(int saveIndex, std::optional<std::string> saveDesc)
{
	engine->SaveGameInfo.SaveGameSlot = saveIndex;
	engine->SaveGameInfo.SaveGameDescription = saveDesc.value_or("");
	engine->TakeSaveSnapshot();
}

// The string made a name, which is set as a bool flag in the player's flag
// base -- added, its expiration the flag base's default (-1) -- and returned
// (DeusEx.dll 0x100144e0; deusex-dll.md, the player).
NameString UDeusExPlayer::SetBoolFlagFromString(const std::string& flagNameString, bool bValue)
{
	NameString flagName = flagNameString;
	if (UFlagBase* flags = FlagBase())
		flags->SetBool(flagName, bValue, true, -1);
	return flagName;
}

void UDeusExPlayer::UnloadTexture(UObject* Texture)
{
	// The original frees the texture's mips; DXEngine keeps a texture's until
	// nothing holds it and a collection frees it (NATIVES.md, implemented
	// not as the original)
}
