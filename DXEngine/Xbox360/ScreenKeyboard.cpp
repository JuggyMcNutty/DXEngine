#include "Precomp.h"
#include "Xbox360/ScreenKeyboard.h"
#include "Engine.h"
#include "Packages/Extension/Windows/TabGroup/URootWindow.h"
#include "Packages/Extension/Windows/Text/UEditWindow.h"
#include "Utils/Logger.h"
#include <xsdk/xam.h>
#include <algorithm>

// The fields DXController's own on-screen keyboard types into, opened by
// the pad's A on them (its NewGameNavController, ComputerScreenLoginNav,
// ComputerScreenATMLoginNav, ComputerScreenATMWithdrawNav): every edit
// window of these screens, with its root window ControllerRootWindow. Its
// other fields -- a save's name, a theme's, a note -- it leaves to a
// keyboard, XAM's here (bugs.md ENG.71).
static bool ControllerTypes(URootWindow* root, UEditWindow* field)
{
	if (!root->IsA("ControllerRootWindow"))
		return false;
	for (UWindow* w = field->parentOwner(); w; w = w->parentOwner())
	{
		if (w->IsA("MenuScreenNewGame") || w->IsA("ComputerScreenLogin") || w->IsA("ComputerScreenATM") ||
			w->IsA("ComputerScreenATMWithdraw"))
			return true;
	}
	return false;
}

ScreenKeyboard& ScreenKeyboard::Get()
{
	static ScreenKeyboard keyboard;
	return keyboard;
}

void ScreenKeyboard::Tick(URootWindow* root)
{
	UEditWindow* focus = root ? UObject::TryCast<UEditWindow>(root->FocusWindow()) : nullptr;

	if (Open)
	{
		uint32_t length = 0;
		uint32_t result = xsdk_xam_wait(&Overlapped, 0, &length);
		if (result == ERROR_IO_INCOMPLETE)
			return;
		Open = false;
		// The field that asked, if it still has the focus: the menu it was
		// on may have gone while XAM's keyboard was up
		if (!Target || focus != Target)
			return;
		LogMessage("ScreenKeyboard: closed, " + std::string(result == ERROR_SUCCESS && Overlapped.extended_error == 0 ? "the text taken" : "cancelled"));
		if (result == ERROR_SUCCESS && Overlapped.extended_error == 0)
		{
			Typed[MaxChars] = 0;
			Target->SetText(ScriptString(Typed));
			engine->OnWindowKeyDown(IK_Enter);
			engine->OnWindowKeyUp(IK_Enter);
		}
		else
		{
			engine->OnWindowKeyDown(IK_Escape);
			engine->OnWindowKeyUp(IK_Escape);
		}
		return;
	}

	// The focus moved: the next field that takes it is asked
	if (focus != Asked)
		Asked = nullptr;
	if (!focus || !focus->bEditable() || focus == Asked)
		return;
	if (ControllerTypes(root, focus))
	{
		Asked = focus;
		LogMessage("ScreenKeyboard: the field is DXController's keyboard's");
		return;
	}

	uint32_t user = XSDK_XAM_USER_NONE;
	char gamertag[XSDK_XAM_GAMERTAG_BYTES];
	if (xsdk_xam_signed_in_user(&user, gamertag) != ERROR_SUCCESS || user == XSDK_XAM_USER_NONE)
		user = 0;

	Asked = focus;
	Target = focus;
	Shown = focus->GetText();
	int limit = focus->maxSize() > 0 ? std::min((int)focus->maxSize(), (int)MaxChars) : (int)MaxChars;
	std::fill(std::begin(Typed), std::end(Typed), 0);
	static const char16_t title[] = u"Deus Ex";
	static const char16_t description[] = u"";
	uint32_t returned = xsdk_xam_keyboard(user, (const uint16_t*)title, (const uint16_t*)description,
		(const uint16_t*)Shown.c_str(), (uint16_t*)Typed, (uint32_t)limit + 1, &Overlapped);
	Open = returned == ERROR_IO_PENDING;
	LogMessage(Open ? "ScreenKeyboard: XAM's keyboard open for an edit field" : "ScreenKeyboard: XAM's keyboard did not open: " + std::to_string(returned));
}
