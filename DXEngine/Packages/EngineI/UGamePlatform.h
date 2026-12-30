#pragma once

#include "Packages/Core/USubsystem.h"
#include <map>
#include <string>

// EngineI.dll's game platform (dx-reverse-info enginei-dll.md), Revision's
// achievements and stats: SteamDrv.dll's subclass keeps them with Steam, this
// one in a file of the engine's own folder, by the owner's choice. Made only
// for a game engine that has one (Active), else GamePlatform.Instance() is
// None, as the original's is without Steam.
class UGamePlatform : public USubsystem
{
public:
	using USubsystem::USubsystem;

	// Whether the ini's GameEngine= is Revision's, whose Init makes the
	// platform of the ini's GamePlatform=; read once
	static bool Active();
	// The platform made and its file read, once the start's map is up
	// (URevGameEngine::Init, Revision.dll 0x10001cd0); None where not Active
	static UGamePlatform* Create();

	// What is stored written to the file, when anything changed since: at
	// each level change and the exit, and Tick's
	void Store();
	// Store's, 5 s after a change: Steam's is told each frame, a file is not
	void Tick(float elapsed);
	void ResetAll();

	void AchievementUnlock(const std::string& name);
	void AchievementClear(const std::string& name);
	bool AchievementQuery(const std::string& name) const;

	void StatStore(const std::string& name, double value);
	// A stat never stored is 0, as one Steam knows is
	double StatQuery(const std::string& name) const;

private:
	void ReadStored();
	void Changed();

	std::string Filename;
	std::map<std::string, bool> Achievements;
	std::map<std::string, double> Stats;
	bool Pending = false;
	float PendingTime = 0.0f;
};
