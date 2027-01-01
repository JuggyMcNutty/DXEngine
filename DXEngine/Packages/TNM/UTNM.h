#pragma once

#include "Packages/Core/UObject.h"
#include <fstream>
#include <regex>
#include <string>
#include <vector>

// The Nameless Mod's classes with state of their own (TNMNative.dll,
// dx-reverse-info tnmnative-dll.md)

// A text log: a file of its own in the engine's folder
class UTNMLog : public UObject
{
public:
	using UObject::UObject;

	std::ofstream File;
};

// The subgroups of the last match, and of the search under way
class UTNMRegEx : public UObject
{
public:
	using UObject::UObject;

	std::vector<std::string> Matched;
	std::vector<std::string> Found;
	bool Searching = false;
};

// What TNM's hooks change in the engine, each once its script asks for it
// (AssertHook)
struct TNMHooks
{
	// tnmTraceTextureFix: Actor.TraceTexture gives the texture of the polygon
	// crossed, a mover's too
	bool TraceTexture = false;

	// tnmSoundModifier: every script sound's volume, radius and pitch times
	// these while Enabled
	bool Sound = false;
	bool SoundEnabled = false;
	float Volume = 1.0f;
	float Radius = 1.0f;
	float Pitch = 1.0f;

	// KentiesUIFix: the UI's scale the player's CustomUIScale, where its
	// class has one
	bool UIScale = false;

	static TNMHooks& Get();

	// The scale the player's CustomUIScale asks, 0 for none
	int PlayerUIScale() const;

	// Whether the scene keeps the whole frame: KentiesUIFix stands in for
	// PreRenderWindows (TNMFU.dll 0x10003a20) and lays the root out alone,
	// where the game's then cuts the scene to the render viewport and stops
	// it with rendering off (Extension.dll 0x1003a7dd). A conversation's bars
	// and a menu's background are drawn over it
	bool SceneWhole() const { return PlayerUIScale() != 0; }
};
