#pragma once

#include "Math/vec.h"
#include <string>

class UClass;
class UWindow;

// RF.dll's game engine (URFGameEngine, dx-reverse-info rf-dll.md), Revision's
// base: what it does that the game's does not, played when the ini's
// GameEngine= names it or Revision's
namespace RFGameEngine
{
	// Read once
	bool Active();

	// The root's MutateNewChild(NewParent, out DesignatedClass), before a
	// window is made: another class in its place, or None for no window
	void MutateNewChild(UWindow* parent, UClass*& cls);
	// The root's ModifyNewChild(NewParent, NewKidOnTheBlock), once it is made
	// and before its InitWindow
	void ModifyNewChild(UWindow* parent, UWindow* child);

	// The windows' scale as RFRootWindow.ResizeRoot works it out from the
	// player's ScaleMode; 0 for a root that is none of RF's
	int UIScale(int width, int height);

	// The console's PrePaintProgress(URL, out FlashFog, out FlashScale) before
	// a frame painted mid-load or at a save, which finds the loading screen
	// and may change the frame's flash; false for a console with none
	bool PrePaintProgress(const std::string& url, vec3& flashFog, vec3& flashScale);
}
