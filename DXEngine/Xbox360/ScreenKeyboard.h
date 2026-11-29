#pragma once

#include <xsdk/kernel.h>
#include "Utils/ScriptString.h"

class URootWindow;
class UEditWindow;

// The Xbox 360's screen keyboard: XAM's, opened for the editable edit window
// that takes the UI's focus (a save's name, a computer's login), with its
// text; the text typed replaces it and Enter is pressed, as a keyboard's
// player ends the field, a cancel pressing Escape. A field that keeps the
// focus after is not asked again until the focus has moved. A field
// DXController's own keyboard types into is left to it.
class ScreenKeyboard
{
public:
	static ScreenKeyboard& Get();

	// Once a frame, from the window's tick
	void Tick(URootWindow* root);

private:
	enum { MaxChars = 256 };

	XAM_OVERLAPPED Overlapped = {};
	bool Open = false;
	UEditWindow* Target = nullptr;
	UEditWindow* Asked = nullptr;
	ScriptString Shown;
	char16_t Typed[MaxChars + 1] = {};
};
