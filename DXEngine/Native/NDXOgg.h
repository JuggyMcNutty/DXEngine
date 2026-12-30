#pragma once

#include "Packages/Core/UObject.h"

// DXOgg.dll's 7 natives (dx-reverse-info dxogg-dll.md)
class NDXOgg
{
public:
	static void RegisterFunctions();

	static void SetCurrentOgg(UObject* Self, const std::string& oggFileIntro, const std::string& oggFileLoop, int playPos, uint8_t transition);
	static void SetCurrentOggWithVolume(UObject* Self, const std::string& oggFileIntro, const std::string& oggFileLoop, int playPos, uint8_t transition, float volume);
	static void GetCurrentSongPosition(UObject* Self, float& ReturnValue);
	static void StopPlayback(UObject* Self);
	static void CheckFiles(UObject* Self, const std::string& oggFileIntro, const std::string& oggFileLoop, BitfieldBool& ReturnValue);
	static void GetNextOggFileIntro(UObject* Self, std::string& ReturnValue);
	static void GetNextOggFileLoop(UObject* Self, std::string& ReturnValue);
};
