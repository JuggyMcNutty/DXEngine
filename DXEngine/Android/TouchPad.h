#pragma once

// Android's on-screen pad: where no pad is connected, a touch screen's
// fingers drive a virtual gamepad of SDL's -- the timeline's (DisplayBackend::
// SimulateGamepadButton, SimulateGamepadAxis) -- so the game reads them as
// a real pad's, DXController's pad mode among them. The move stick where a
// finger lands on the lower left; a drag on the right half to look, as a
// mouse turns the view (TakeLook, the game's raw mouse); the face buttons,
// the triggers, the shoulders, Back and Start as a phone shooter lays them
// out, drawn over the frame as outlines (TouchPad::Draw). A finger on none
// of them is the game's as SDL's mouse: a tap on the game's menus.
class TouchPad
{
public:
	static TouchPad& Get();

	// Hooked into the window's events at the engine's start
	void Install();

	// Drawn over the frame, the canvas's size in pixels
	void Draw(float width, float height);

	// The look's drag since the last call, whole mouse counts, the rest kept
	void TakeLook(int& dx, int& dy);

private:
	TouchPad() = default;
};
