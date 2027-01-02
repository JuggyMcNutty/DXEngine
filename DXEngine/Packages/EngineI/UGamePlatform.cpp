
#include "Precomp.h"
#include "UGamePlatform.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Package/Package.h"
#include "Packages/Core/UClass.h"
#include "Utils/File.h"
#include "Utils/JsonValue.h"
#include "Utils/Logger.h"
#include "Utils/StrTools.h"

// Steam takes a stat's or an achievement's name in any case
static std::string Key(std::string name)
{
	for (char& c : name)
	{
		if (c >= 'a' && c <= 'z')
			c -= 'a' - 'A';
	}
	return name;
}

bool UGamePlatform::Active()
{
	static int active = -1;
	if (active < 0)
		active = StrTools::equals_ignore_case(engine->packages->GetIniValue("system", "Engine.Engine", "GameEngine", "Engine.GameEngine"), "Revision.RevGameEngine") ? 1 : 0;
	return active == 1;
}

UGamePlatform* UGamePlatform::Create()
{
	// The ini's GamePlatform= names SteamDrv's class, which is in no package:
	// any name there is this one, none no platform
	if (!Active() || engine->LaunchInfo.dedicatedServer || engine->packages->GetIniValue("system", "Engine.Engine", "GamePlatform", "").empty())
		return nullptr;
	try
	{
		Package* package = engine->packages->GetPackage("EngineI");
		auto platform = UObject::TryCast<UGamePlatform>(engine->packages->GetTransientPackage()->NewObject("GamePlatform", package->GetClass("GamePlatform"), ObjectFlags::Transient));
		if (platform)
			platform->ReadStored();
		return platform;
	}
	catch (const std::exception& e)
	{
		LogMessage(std::string("Failed to load GamePlatform class: ") + e.what());
		return nullptr;
	}
}

void UGamePlatform::ReadStored()
{
	Filename = (Directory::engineUserDir() / "Achievements.json").string();
	std::error_code ec;
	if (!std::filesystem::exists(Filename, ec))
		return;
	try
	{
		JsonValue file = JsonValue::parse(File::read_all_text(Filename));
		for (const auto& it : file.prop("Achievements").properties())
		{
			if (it.second.is_boolean())
				Achievements[Key(it.first)] = it.second.to_boolean();
		}
		for (const auto& it : file.prop("Stats").properties())
		{
			if (it.second.is_number())
				Stats[Key(it.first)] = it.second.to_number();
		}
	}
	catch (const std::exception& e)
	{
		// Kept aside, not written over: the player's achievements are in it
		std::error_code renamed;
		Directory::rename(Filename, Filename + ".unread", renamed);
		LogMessage("Achievements: " + Filename + " cannot be read, kept as Achievements.json.unread: " + e.what());
	}
}

void UGamePlatform::Changed()
{
	if (!Pending)
		PendingTime = 0.0f;
	Pending = true;
}

void UGamePlatform::Tick(float elapsed)
{
	if (!Pending)
		return;
	PendingTime += elapsed;
	if (PendingTime >= 5.0f)
		Store();
}

void UGamePlatform::Store()
{
	if (!Pending)
		return;
	Pending = false;
	JsonValue achievements = JsonValue::object();
	for (const auto& it : Achievements)
		achievements.add(it.first, JsonValue::boolean(it.second));
	JsonValue stats = JsonValue::object();
	for (const auto& it : Stats)
		stats.add(it.first, JsonValue::number(it.second));
	JsonValue file = JsonValue::object();
	file.add("Achievements", achievements);
	file.add("Stats", stats);
	try
	{
		const std::string text = file.to_json(true);
		Directory::create(Directory::engineUserDir().string());
		File::replace_all_bytes(Filename, text.data(), text.size());
	}
	catch (const std::exception& e)
	{
		LogMessage("Achievements: " + Filename + " not written: " + e.what());
	}
}

void UGamePlatform::ResetAll()
{
	Achievements.clear();
	Stats.clear();
	Changed();
}

void UGamePlatform::AchievementUnlock(const std::string& name)
{
	if (name.empty() || AchievementQuery(name))
		return;
	Achievements[Key(name)] = true;
	Changed();
}

void UGamePlatform::AchievementClear(const std::string& name)
{
	if (Achievements.erase(Key(name)))
		Changed();
}

bool UGamePlatform::AchievementQuery(const std::string& name) const
{
	auto it = Achievements.find(Key(name));
	return it != Achievements.end() && it->second;
}

void UGamePlatform::StatStore(const std::string& name, double value)
{
	if (name.empty())
		return;
	auto it = Stats.find(Key(name));
	if (it != Stats.end() && it->second == value)
		return;
	Stats[Key(name)] = value;
	Changed();
}

double UGamePlatform::StatQuery(const std::string& name) const
{
	auto it = Stats.find(Key(name));
	return it != Stats.end() ? it->second : 0.0;
}
