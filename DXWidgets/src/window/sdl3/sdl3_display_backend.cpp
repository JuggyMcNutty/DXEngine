#include "sdl3_display_backend.h"
#include "sdl3_display_window.h"
#include <cmath>
#include <algorithm>
#include <stdexcept>
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_hints.h>

#ifndef WIN32
#include <sys/stat.h>
#include <cstdio>
#include <cstdlib>

// In a rootless container (podman's, so distrobox's and toolbox's) the
// host's root is not mapped into the user namespace: what it owns shows as
// the overflow uid, and libudev's monitor drops each message from a sender
// other than uid 0, so SDL's udev enumeration never hears of a pad plugged
// in after the start. SDL watches /dev/input itself only in a Flatpak or a
// Snap (SDL_GetSandbox); there it is asked to (SDL_JOYSTICK_DISABLE_UDEV).
static bool HostRootUnmapped()
{
	struct stat st;
	if (stat("/dev/input", &st) != 0)
		return false;
	unsigned long overflow = 65534;
	if (FILE* file = fopen("/proc/sys/kernel/overflowuid", "r"))
	{
		if (fscanf(file, "%lu", &overflow) != 1)
			overflow = 65534;
		fclose(file);
	}
	return st.st_uid == overflow;
}
#endif

SDL3DisplayBackend::SDL3DisplayBackend()
{
	// Alt+F4 the keys it is, as the Win32 window takes them and the
	// original's (windrv-dll.md, the keys): SDL's Windows video closes the
	// window on it by default
	SDL_SetHint(SDL_HINT_WINDOWS_CLOSE_ON_ALT_F4, "0");
#ifndef WIN32
	if (HostRootUnmapped())
		SDL_SetHint("SDL_JOYSTICK_DISABLE_UDEV", "1");
#endif
#ifdef __ANDROID__
	// Text input on is no call for the system's keyboard on the screen: SDL
	// shows it there whenever text input starts with no keyboard attached,
	// and the game turns text input on in every menu. A pad-first device
	// types through the game's own (DXController's keyboard)
	SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
#endif

	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD))
		throw std::runtime_error(std::string("Unable to initialize SDL:") + SDL_GetError());

	SDL3DisplayWindow::PaintEventNumber = SDL_RegisterEvents(1);

	// Each pad open as a gamepad, as SDL2's window opens its game
	// controllers: SDL sends a gamepad's button events only for one open.
	int count = 0;
	SDL_JoystickID* ids = SDL_GetGamepads(&count);
	for (int i = 0; ids && i < count; i++)
		SDL_OpenGamepad(ids[i]);
	SDL_free(ids);
}

// A pad's sticks, triggers and buttons
static void ReadGamepad(SDL_Gamepad* pad, GamepadState& state)
{
	static const SDL_GamepadAxis axes[(int)GamepadAxis::Count] =
	{
		SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY,
		SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY,
		SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER
	};
	for (int i = 0; i < (int)GamepadAxis::Count; i++)
	{
		float v = SDL_GetGamepadAxis(pad, axes[i]) / 32767.0f;
		state.Axes[i] = v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v;
	}

	// GamepadButton's order is SDL's: south, east, west and north its A, B,
	// X and Y.
	static const SDL_GamepadButton buttons[(int)GamepadButton::Count] =
	{
		SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
		SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_GUIDE, SDL_GAMEPAD_BUTTON_START,
		SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
		SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
		SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT
	};
	for (int i = 0; i < (int)GamepadButton::Count; i++)
		state.Buttons[i] = SDL_GetGamepadButton(pad, buttons[i]);

	state.Connected = true;
}

static const char* GamepadTypeName(SDL_GamepadType type)
{
	switch (type)
	{
	case SDL_GAMEPAD_TYPE_STANDARD: return "Standard";
	case SDL_GAMEPAD_TYPE_XBOX360: return "Xbox360";
	case SDL_GAMEPAD_TYPE_XBOXONE: return "XboxOne";
	case SDL_GAMEPAD_TYPE_PS3: return "PS3";
	case SDL_GAMEPAD_TYPE_PS4: return "PS4";
	case SDL_GAMEPAD_TYPE_PS5: return "PS5";
	case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: return "SwitchPro";
	case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT: return "JoyconLeft";
	case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: return "JoyconRight";
	case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "JoyconPair";
	case SDL_GAMEPAD_TYPE_GAMECUBE: return "GameCube";
	default: return "Unknown";
	}
}

bool SDL3DisplayBackend::GetGamepadState(GamepadState& state)
{
	state = {};

	// Controllers can be plugged in or out at any time; keep the first
	// attached one, and look again when it goes away. One the constructor
	// opened is taken as it is, so that its one close here as it goes frees
	// it (opening is reference-counted; bugs.md WIN.57); one plugged in
	// later is opened here.
	if (Gamepad && !SDL_GamepadConnected(Gamepad))
	{
		SDL_CloseGamepad(Gamepad);
		Gamepad = nullptr;
	}
	if (!Gamepad)
	{
		int count = 0;
		SDL_JoystickID* ids = SDL_GetGamepads(&count);
		if (ids && count > 0)
		{
			Gamepad = SDL_GetGamepadFromID(ids[0]);
			if (!Gamepad)
				Gamepad = SDL_OpenGamepad(ids[0]);
		}
		SDL_free(ids);
	}
	if (!Gamepad)
		return false;

	ReadGamepad(Gamepad, state);
	return true;
}

// Every attached pad (DXEngine's DXController mode): one gone closed, once,
// which frees one the constructor opened too (bugs.md WIN.57); one not open
// yet opened; the sensors asked for switched on as each is first seen.
void SDL3DisplayBackend::GetGamepads(std::vector<GamepadFullState>& pads)
{
	pads.clear();
	for (auto it = Pads.begin(); it != Pads.end();)
	{
		if (!SDL_GamepadConnected(it->Pad))
		{
			if (Gamepad == it->Pad)
				Gamepad = nullptr;
			SDL_CloseGamepad(it->Pad);
			it = Pads.erase(it);
		}
		else
		{
			++it;
		}
	}

	int count = 0;
	SDL_JoystickID* ids = SDL_GetGamepads(&count);
	for (int i = 0; ids && i < count; i++)
	{
		SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
		if (!pad)
			pad = SDL_OpenGamepad(ids[i]);
		if (!pad)
			continue;
		auto open = std::find_if(Pads.begin(), Pads.end(), [&](const OpenPad& p) { return p.Pad == pad; });
		if (open == Pads.end())
		{
			Pads.push_back({ pad, false, false });
			open = Pads.end() - 1;
		}
		if (open->Gyro != WantGyro)
		{
			if (SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO))
				SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, WantGyro);
			open->Gyro = WantGyro;
		}
		if (open->Accel != WantAccel)
		{
			if (SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL))
				SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, WantAccel);
			open->Accel = WantAccel;
		}

		GamepadFullState state;
		ReadGamepad(pad, state);
		state.Id = (unsigned int)SDL_GetGamepadID(pad);
		state.Type = GamepadTypeName(SDL_GetGamepadType(pad));
		// SDL's buttons from MISC1 to MISC6 are GamepadExtraButton's order
		for (int b = 0; b < (int)GamepadExtraButton::Count; b++)
			state.Extra[b] = SDL_GetGamepadButton(pad, (SDL_GamepadButton)(SDL_GAMEPAD_BUTTON_MISC1 + b));
		if (WantGyro && SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO))
			SDL_GetGamepadSensorData(pad, SDL_SENSOR_GYRO, state.Gyro, 3);
		if (WantAccel && SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL))
			SDL_GetGamepadSensorData(pad, SDL_SENSOR_ACCEL, state.Accel, 3);
		if (SDL_GetNumGamepadTouchpads(pad) > 0)
		{
			bool down = false;
			float x = 0.0f, y = 0.0f, pressure = 0.0f;
			if (SDL_GetGamepadTouchpadFinger(pad, 0, 0, &down, &x, &y, &pressure) && down)
			{
				state.Touching = true;
				state.Touch[0] = x;
				state.Touch[1] = y;
			}
		}
		if (SDL_Joystick* joystick = SDL_GetGamepadJoystick(pad))
		{
			int axes = SDL_GetNumJoystickAxes(joystick);
			for (int a = 0; a < axes; a++)
				state.JoystickAxes.push_back(std::clamp(SDL_GetJoystickAxis(joystick, a) / 32767.0f, -1.0f, 1.0f));
		}
		pads.push_back(std::move(state));
	}
	SDL_free(ids);
}

void SDL3DisplayBackend::SetGamepadSensors(bool gyro, bool accel)
{
	WantGyro = gyro;
	WantAccel = accel;
}

void SDL3DisplayBackend::SetGamepadKeyEmulation(bool enable)
{
	SDL3DisplayWindow::GamepadKeyEmulation = enable;
}

// The key's event as the keyboard's: its modifiers those the timeline holds
// and its locks, Num Lock and Caps Lock toggled by their presses, and the
// keycode SDL puts in a key event.
bool SDL3DisplayBackend::SimulateKey(const std::string& name, bool down)
{
	SDL_Scancode scancode = SDL_GetScancodeFromName(name.c_str());
	if (scancode == SDL_SCANCODE_UNKNOWN || SDL3DisplayWindow::WindowList.empty())
		return false;
	if (down && !SDL3DisplayWindow::SimulatedKeys[scancode])
	{
		if (scancode == SDL_SCANCODE_NUMLOCKCLEAR)
			SDL3DisplayWindow::SimulatedNumLock = !SDL3DisplayWindow::SimulatedNumLock;
		else if (scancode == SDL_SCANCODE_CAPSLOCK)
			SDL3DisplayWindow::SimulatedCapsLock = !SDL3DisplayWindow::SimulatedCapsLock;
	}
	SDL3DisplayWindow::SimulatedKeys[scancode] = down;

	static const struct { SDL_Scancode key; SDL_Keymod mod; } modifiers[] = {
		{ SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT }, { SDL_SCANCODE_RSHIFT, SDL_KMOD_RSHIFT },
		{ SDL_SCANCODE_LCTRL, SDL_KMOD_LCTRL }, { SDL_SCANCODE_RCTRL, SDL_KMOD_RCTRL },
		{ SDL_SCANCODE_LALT, SDL_KMOD_LALT }, { SDL_SCANCODE_RALT, SDL_KMOD_RALT },
		{ SDL_SCANCODE_LGUI, SDL_KMOD_LGUI }, { SDL_SCANCODE_RGUI, SDL_KMOD_RGUI },
	};
	SDL_Keymod mod = SDL_KMOD_NONE;
	for (const auto& m : modifiers)
		if (SDL3DisplayWindow::SimulatedKeys[m.key])
			mod |= m.mod;
	if (SDL3DisplayWindow::SimulatedNumLock)
		mod |= SDL_KMOD_NUM;
	if (SDL3DisplayWindow::SimulatedCapsLock)
		mod |= SDL_KMOD_CAPS;

	SDL_Event event = {};
	event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	event.key.windowID = SDL3DisplayWindow::WindowList.begin()->first;
	event.key.which = SDL3DisplayWindow::SimulatedKeyboard;
	event.key.scancode = scancode;
	event.key.key = SDL_GetKeyFromScancode(scancode, mod, true);
	event.key.mod = mod;
	event.key.down = down;
	return SDL_PushEvent(&event);
}

bool SDL3DisplayBackend::SimulateKeyLayout(const std::string& family)
{
	if (!family.empty() && family != "QWERTY" && family != "QWERTZ" && family != "AZERTY" && family != "Dvorak" && family != "Swedish" && family != "ABNT" && family != "JP106")
		return false;
	SDL3DisplayWindow::SimulatedLayout = family;
	return true;
}

// The timeline's pad: a virtual gamepad of SDL's, its axes and buttons in
// SDL's gamepad order (GamepadAxis's and GamepadButton's), named by the
// vendor and product ids a run's SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT
// can keep alone.
SDL_Joystick* SDL3DisplayBackend::VirtualPad()
{
	if (Virtual)
		return Virtual;
	SDL_VirtualJoystickDesc desc;
	SDL_INIT_INTERFACE(&desc);
	desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
	desc.vendor_id = 0x1209;
	desc.product_id = 0xd0d1;
	desc.naxes = (Uint16)GamepadAxis::Count;
	desc.nbuttons = (Uint16)GamepadButton::Count;
	desc.axis_mask = (1u << (int)GamepadAxis::Count) - 1;
	desc.button_mask = (1u << (int)GamepadButton::Count) - 1;
	desc.name = "DXEngine's timeline pad";
	SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
	if (id)
		Virtual = SDL_OpenJoystick(id);
	return Virtual;
}

bool SDL3DisplayBackend::SimulateGamepadButton(GamepadButton button, bool down)
{
	SDL_Joystick* pad = VirtualPad();
	return pad && SDL_SetJoystickVirtualButton(pad, (int)button, down);
}

bool SDL3DisplayBackend::SimulateGamepadAxis(GamepadAxis axis, float value)
{
	SDL_Joystick* pad = VirtualPad();
	if (!pad)
		return false;
	// A trigger's axis is the whole range, the released at its least.
	bool trigger = axis == GamepadAxis::LeftTrigger || axis == GamepadAxis::RightTrigger;
	float v = trigger ? std::fmin(std::fmax(value, 0.0f), 1.0f) * 2.0f - 1.0f : std::fmin(std::fmax(value, -1.0f), 1.0f);
	Sint16 raw = (Sint16)std::lround(v < 0.0f ? v * 32768.0f : v * 32767.0f);
	return SDL_SetJoystickVirtualAxis(pad, (int)axis, raw);
}

std::unique_ptr<DisplayWindow> SDL3DisplayBackend::Create(DisplayWindowHost* windowHost, WidgetType type, DisplayWindow* owner, RenderAPI renderAPI)
{
	return std::make_unique<SDL3DisplayWindow>(windowHost, type, static_cast<SDL3DisplayWindow*>(owner), renderAPI);
}

void SDL3DisplayBackend::ProcessEvents()
{
	SDL3DisplayWindow::ProcessEvents();
}

void SDL3DisplayBackend::RunLoop()
{
	SDL3DisplayWindow::RunLoop();
}

void SDL3DisplayBackend::ExitLoop()
{
	SDL3DisplayWindow::ExitLoop();
}

// The display the windows are on, whose modes full screen takes
// (SDL3DisplayWindow::SetFullscreenMode): a window's, or the primary
// display's before there is one
static SDL_DisplayID WindowsDisplay()
{
	for (const auto& it : SDL3DisplayWindow::WindowList)
	{
		if (SDL_DisplayID display = SDL_GetDisplayForWindow(it.second->Handle.window))
			return display;
	}
	return SDL_GetPrimaryDisplay();
}

Size SDL3DisplayBackend::GetScreenSize()
{
	// The bounds are in SDL's window units -- pixels, or on Wayland points,
	// the desktop mode's density apart -- and a window's display scale is
	// the density times the content scale: the bounds over the content
	// scale are DIPs on every driver
	SDL_DisplayID display = WindowsDisplay();
	SDL_Rect rect = {};
	if (!display || !SDL_GetDisplayBounds(display, &rect))
		throw std::runtime_error(std::string("Unable to get screen size:") + SDL_GetError());
	double scale = SDL_GetDisplayContentScale(display);
	if (!(scale > 0.0))
		scale = 1.0;
	return { rect.w / scale, rect.h / scale };
}

// The display's usable bounds (Windows' work area, X11's _NET_WORKAREA), in
// DIPs as GetScreenSize's
Rect SDL3DisplayBackend::GetScreenWorkArea()
{
	SDL_DisplayID display = WindowsDisplay();
	SDL_Rect rect = {};
	if (!display || !SDL_GetDisplayUsableBounds(display, &rect))
		return DisplayBackend::GetScreenWorkArea();
	double scale = SDL_GetDisplayContentScale(display);
	if (!(scale > 0.0))
		scale = 1.0;
	return Rect::xywh(rect.x / scale, rect.y / scale, rect.w / scale, rect.h / scale);
}

std::vector<Size> SDL3DisplayBackend::GetFullscreenModes()
{
	std::vector<Size> modes;
	SDL_DisplayID display = WindowsDisplay();
	int count = 0;
	if (SDL_DisplayMode** list = SDL_GetFullscreenDisplayModes(display, &count))
	{
		for (int i = 0; i < count; i++)
		{
			Size size(list[i]->w, list[i]->h);
			if (std::find(modes.begin(), modes.end(), size) == modes.end())
				modes.push_back(size);
		}
		SDL_free(list);
	}
	if (modes.empty())
	{
		if (const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(display))
			modes.push_back(Size(desktop->w, desktop->h));
	}
	return modes;
}

void* SDL3DisplayBackend::StartTimer(int timeoutMilliseconds, std::function<void()> onTimer)
{
	return SDL3DisplayWindow::StartTimer(timeoutMilliseconds, std::move(onTimer));
}

void SDL3DisplayBackend::StopTimer(void* timerID)
{
	SDL3DisplayWindow::StopTimer(timerID);
}
