#pragma once

#include "Packages/Engine/Actors/UActor.h"
#include <string>

// DXOgg.dll's actor (dx-reverse-info dxogg-dll.md), the Ogg music of
// Revision, The Nameless Mod and others: one player for them all, whose fades
// each of them runs by its own tick, as the original's.
class UDXOgg : public UActor
{
public:
	using UActor::UActor;

	void Tick(float elapsed) override;
};

namespace DXOggPlayer
{
	void SetCurrentOgg(const std::string& intro, const std::string& loop, int position, uint8_t transition, float volume);
	void StopPlayback();
	// False, the script's value left as it is, while nothing plays
	bool GetPosition(float& seconds);
	// Whether OggPath's folder has the file; logged when not
	bool CheckFile(const std::string& name);
	const std::string& NextIntro();
	const std::string& NextLoop();

	void Tick(float elapsed);
	// The menu's Music slider, which DXOgg.dll takes from the game's
	// SetInstantMusicVolume
	void SetMusicVolume(uint8_t volume);
	// A level loaded in place of another: the music stops when neither it nor
	// the Entry level has a DXOgg actor, the last gone with the level left
	void LevelLoaded();
}
