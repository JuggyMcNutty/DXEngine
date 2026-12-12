#include "Precomp.h"
#include "Android/TouchPad.h"
#include "Render/RenderSubsystem.h"
#include "Engine.h"
#include <cstring>
#include "LauncherSettings.h"
#include "Utils/Logger.h"
#include <dxwidgets/window/window.h>
#include "../../DXWidgets/src/window/sdl3/sdl3_display_window.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <cmath>
#include <mutex>

// The controls' places, fractions of the screen (x of its width, y of its
// height); a radius a fraction of its height. The sticks have no fixed
// place: each is where its finger lands in its zone, the lower half's left
// or the middle's right of it.
namespace
{
	struct Button
	{
		GamepadButton Button;
		float X, Y, R;
		const char* Label;
	};

	struct Trigger
	{
		GamepadAxis Axis;
		float X, Y, R;
	};

	// A phone shooter's layout, DXController's roles (its README): the move
	// stick on the left, a drag on the right half to look; the face buttons
	// a cluster at the bottom right, A jump, B reload, X use, Y ammo; RT fire
	// large above them, LT the scope left of it; LB and RB, the inventory's
	// and the augmentations' wheels, small at the top corners; Back and Start,
	// the persona menu and the main menu, small at the top's middle; L3
	// crouch by the move stick. No d-pad: the wheel takes the belt.
	const Button Buttons[] =
	{
		{ GamepadButton::A,             0.915f, 0.86f, 0.060f, "A" },
		{ GamepadButton::B,             0.965f, 0.66f, 0.050f, "B" },
		{ GamepadButton::X,             0.805f, 0.86f, 0.060f, "X" },
		{ GamepadButton::Y,             0.865f, 0.66f, 0.050f, "Y" },
		{ GamepadButton::LeftShoulder,  0.05f, 0.10f, 0.050f, "LB" },
		{ GamepadButton::RightShoulder, 0.95f, 0.10f, 0.050f, "RB" },
		{ GamepadButton::Back,          0.44f, 0.07f, 0.040f, "Back" },
		{ GamepadButton::Start,         0.56f, 0.07f, 0.040f, "Start" },
		{ GamepadButton::LeftStick,     0.05f, 0.56f, 0.050f, "L3" },
	};

	const Trigger Triggers[] =
	{
		{ GamepadAxis::RightTrigger, 0.905f, 0.42f, 0.080f },
		{ GamepadAxis::LeftTrigger,  0.775f, 0.42f, 0.060f },
	};

	// A stick's travel, of the screen's height, to full deflection
	const float StickRange = 0.11f;

	enum class Kind { None, LeftStick, Look, Button, Trigger };

	struct Finger
	{
		SDL_FingerID Id = 0;
		Kind What = Kind::None;
		int Index = 0;
		float CX = 0, CY = 0;   // a stick's centre, where it landed
		float X = 0, Y = 0;     // its place now
		float LX = 0, LY = 0;   // a look's last place, its moves taken from it
	};

	std::mutex Lock;
	Finger Fingers[10];
	// The look's move not yet taken by the game, its pixels; the screen's
	// size and the sensitivity
	float LookX = 0, LookY = 0;
	float ScreenW = 1920, ScreenH = 1080;
	float LookScale = 0.5f;
	std::atomic<bool> Shown{ false };
	float Aspect = 16.0f / 9.0f;   // width over height, the last drawn frame's

	// Whether a real pad is attached: the overlay then gives way to it
	bool RealPad()
	{
		int count = 0;
		SDL_JoystickID* ids = SDL_GetGamepads(&count);
		bool real = false;
		for (int i = 0; ids && i < count && !real; i++)
			real = !SDL_IsJoystickVirtual(ids[i]);
		SDL_free(ids);
		return real;
	}

	float Dist(float ax, float ay, float bx, float by)
	{
		// In screen heights, x scaled by the aspect so a circle is round
		float dx = (ax - bx) * Aspect, dy = ay - by;
		return std::sqrt(dx * dx + dy * dy);
	}

	void SetStick(int stick, float dx, float dy)
	{
		auto* backend = DisplayBackend::Get();
		float x = std::fmax(-1.0f, std::fmin(1.0f, dx * Aspect / StickRange));
		float y = std::fmax(-1.0f, std::fmin(1.0f, dy / StickRange));
		backend->SimulateGamepadAxis(stick == 0 ? GamepadAxis::LeftX : GamepadAxis::RightX, x);
		backend->SimulateGamepadAxis(stick == 0 ? GamepadAxis::LeftY : GamepadAxis::RightY, y);
	}

	void Release(Finger& f)
	{
		auto* backend = DisplayBackend::Get();
		switch (f.What)
		{
		case Kind::LeftStick: SetStick(0, 0, 0); break;
		case Kind::Button: backend->SimulateGamepadButton(Buttons[f.Index].Button, false); break;
		case Kind::Trigger: backend->SimulateGamepadAxis(Triggers[f.Index].Axis, 0.0f); break;
		default: break;
		}
		f = Finger();
	}

	bool AnyHeld()
	{
		for (const Finger& f : Fingers)
			if (f.What != Kind::None)
				return true;
		return false;
	}

	// A finger's first place: a control's, or none (the game's mouse then)
	bool Take(Finger& f, float x, float y)
	{
		for (int i = 0; i < (int)(sizeof(Buttons) / sizeof(Buttons[0])); i++)
		{
			if (Dist(x, y, Buttons[i].X, Buttons[i].Y) <= Buttons[i].R * 1.3f)
			{
				f.What = Kind::Button;
				f.Index = i;
				DisplayBackend::Get()->SimulateGamepadButton(Buttons[i].Button, true);
				return true;
			}
		}
		for (int i = 0; i < (int)(sizeof(Triggers) / sizeof(Triggers[0])); i++)
		{
			if (Dist(x, y, Triggers[i].X, Triggers[i].Y) <= Triggers[i].R * 1.3f)
			{
				f.What = Kind::Trigger;
				f.Index = i;
				DisplayBackend::Get()->SimulateGamepadAxis(Triggers[i].Axis, 1.0f);
				return true;
			}
		}
		// The move stick, where it lands on the lower left; the look, a drag
		// anywhere else on the right half but the buttons; the top's band
		// and the left's upper part the game's (its menus by tap)
		if (y > 0.40f && x < 0.40f)
			f.What = Kind::LeftStick;
		else if (x >= 0.40f && y > 0.15f)
			f.What = Kind::Look;
		else
			return false;
		f.CX = f.X = f.LX = x;
		f.CY = f.Y = f.LY = y;
		return true;
	}

	bool OnFinger(const SDL_TouchFingerEvent& e)
	{
		if (!Shown.load())
			return false;
		std::lock_guard<std::mutex> guard(Lock);
		Finger* f = nullptr;
		for (Finger& each : Fingers)
			if (each.What != Kind::None && each.Id == e.fingerID)
				f = &each;
		bool took = false;
		if (e.type == SDL_EVENT_FINGER_DOWN)
		{
			for (Finger& each : Fingers)
			{
				if (each.What == Kind::None)
				{
					each.Id = e.fingerID;
					took = Take(each, e.x, e.y);
					if (!took)
						each = Finger();
					break;
				}
			}
		}
		else if (f && e.type == SDL_EVENT_FINGER_MOTION)
		{
			f->X = e.x;
			f->Y = e.y;
			if (f->What == Kind::LeftStick)
			{
				SetStick(0, f->X - f->CX, f->Y - f->CY);
			}
			else if (f->What == Kind::Look)
			{
				// The finger's move, in the screen's pixels times the
				// sensitivity, the game's raw mouse: the view turns by it as
				// by a mouse (Engine::ApplyRawMouseMove)
				LookX += (f->X - f->LX) * ScreenW * LookScale;
				LookY += (f->Y - f->LY) * ScreenH * LookScale;
				f->LX = f->X;
				f->LY = f->Y;
			}
			took = true;
		}
		else if (f)
		{
			Release(*f);
			took = true;
		}
		SDL3DisplayWindow::TouchMouseHeld = AnyHeld();
		return took;
	}

	// The labels' letters as strokes on a 4 x 6 grid, each a list of
	// segments (x0 y0 x1 y1), drawn as lines: a font of the overlay's own,
	// as large as its buttons want, where the game's are small bitmaps
	struct Glyph
	{
		char C;
		const char* Segments;
	};
	const Glyph Glyphs[] =
	{
		{ 'A', "0620 2046 1333" },
		{ 'B', "0600 0030 3041 4142 4233 0333 3344 4445 4536 3606" },
		{ 'X', "0046 0640" },
		{ 'Y', "0023 4023 2326" },
		{ 'L', "0006 0646" },
		{ 'R', "0600 0030 3041 4142 4233 0333 3346" },
		{ 'T', "0040 2026" },
		{ 'S', "4010 1001 0102 0213 1333 3344 4445 4536 3606" },
		{ 'a', "1131 3142 4246 4616 1605 0504 0413 1343" },
		{ 'c', "4111 1102 0205 0516 1646" },
		{ 'k', "0006 0441 0446" },
		{ 'r', "1116 1331 3141" },
		{ 't', "2025 2536 1141" },
		{ 'U', "0005 0516 1636 3645 4540" },
		{ 'p', "0108 0141 4144 4404" },
		{ 'D', "0006 0030 3041 4145 4536 3606" },
		{ 'o', "1131 3142 4245 4536 3616 1605 0502 0211" },
		{ 'w', "0106 0624 2446 4641" },
		{ 'n', "1116 1231 3142 4246" },
		{ 'M', "0600 0023 2340 4046" },
		{ 'v', "0126 2641" },
		{ 'e', "0444 4442 4231 3111 1102 0205 0516 1646" },
		{ 'l', "2025 2536" },
		{ '3', "0040 4022 2243 4346 4606" },
	};

	// A label centred on (cx, cy), h pixels tall, in stroked letters
	void Label(RenderSubsystem* r, const char* text, float cx, float cy, float h, vec4 color)
	{
		float unit = h / 6.0f, advance = unit * 5.5f;
		size_t n = std::strlen(text);
		float x0 = cx - (advance * n - unit * 1.5f) * 0.5f, y0 = cy - h * 0.5f;
		for (size_t i = 0; i < n; i++)
		{
			const char* seg = nullptr;
			for (const Glyph& g : Glyphs)
				if (g.C == text[i])
				{
					seg = g.Segments;
					break;
				}
			float ox = x0 + advance * i;
			// Each segment four digits, a space between
			for (; seg && std::strlen(seg) >= 4; seg += seg[4] ? 5 : 4)
				r->Draw2DLine(color, 0, vec3(ox + (seg[0] - '0') * unit, y0 + (seg[1] - '0') * unit, 1.0f),
					vec3(ox + (seg[2] - '0') * unit, y0 + (seg[3] - '0') * unit, 1.0f));
		}
	}

	void Ring(RenderSubsystem* r, float cx, float cy, float rad, vec4 color, int segments = 32)
	{
		for (int i = 0; i < segments; i++)
		{
			float a0 = 6.2831853f * i / segments, a1 = 6.2831853f * (i + 1) / segments;
			r->Draw2DLine(color, 0, vec3(cx + std::cos(a0) * rad, cy + std::sin(a0) * rad, 1.0f),
				vec3(cx + std::cos(a1) * rad, cy + std::sin(a1) * rad, 1.0f));
		}
	}
}

TouchPad& TouchPad::Get()
{
	static TouchPad pad;
	return pad;
}

void TouchPad::Install()
{
	SDL3DisplayWindow::FingerHook = OnFinger;
	LogMessage("Touch: the on-screen pad, where no pad is connected");
}

void TouchPad::Draw(float width, float height)
{
	if (width <= 0 || height <= 0)
		return;
	Aspect = width / height;
	{
		std::lock_guard<std::mutex> guard(Lock);
		ScreenW = width;
		ScreenH = height;
		LookScale = LauncherSettings::Get().Touch.LookSensitivity * 0.5f;
	}
	bool show = LauncherSettings::Get().Touch.Enabled && !RealPad();
	if (show != Shown.load())
	{
		Shown.store(show);
		if (!show)
		{
			std::lock_guard<std::mutex> guard(Lock);
			for (Finger& f : Fingers)
				if (f.What != Kind::None)
					Release(f);
			SDL3DisplayWindow::TouchMouseHeld = false;
		}
		LogMessage(show ? "Touch: the on-screen pad shown, no pad connected" : "Touch: a pad connected, the on-screen pad hidden");
	}
	if (!show)
		return;

	RenderSubsystem* r = engine->render.get();
	const vec4 idle(0.75f, 0.80f, 0.95f, 1.0f), held(1.0f, 1.0f, 1.0f, 1.0f);
	std::lock_guard<std::mutex> guard(Lock);
	auto heldOf = [](Kind kind, int index) {
		for (const Finger& f : Fingers)
			if (f.What == kind && f.Index == index)
				return true;
		return false;
	};
	for (int i = 0; i < (int)(sizeof(Buttons) / sizeof(Buttons[0])); i++)
	{
		const Button& b = Buttons[i];
		bool on = heldOf(Kind::Button, i);
		Ring(r, b.X * width, b.Y * height, b.R * height, on ? held : idle);
		if (on)
			Ring(r, b.X * width, b.Y * height, b.R * height * 0.8f, held);
		Label(r, b.Label, b.X * width, b.Y * height, b.R * height * (std::strlen(b.Label) > 2 ? 0.45f : 0.8f), on ? held : idle);
	}
	for (int i = 0; i < (int)(sizeof(Triggers) / sizeof(Triggers[0])); i++)
	{
		const Trigger& t = Triggers[i];
		bool on = heldOf(Kind::Trigger, i);
		float x = t.X * width, y = t.Y * height, s = t.R * height;
		vec4 c = on ? held : idle;
		r->Draw2DLine(c, 0, vec3(x - s, y - s * 0.6f, 1), vec3(x + s, y - s * 0.6f, 1));
		r->Draw2DLine(c, 0, vec3(x + s, y - s * 0.6f, 1), vec3(x + s, y + s * 0.6f, 1));
		r->Draw2DLine(c, 0, vec3(x + s, y + s * 0.6f, 1), vec3(x - s, y + s * 0.6f, 1));
		r->Draw2DLine(c, 0, vec3(x - s, y + s * 0.6f, 1), vec3(x - s, y - s * 0.6f, 1));
		Label(r, t.Axis == GamepadAxis::LeftTrigger ? "LT" : "RT", x, y, s * 0.8f, c);
	}
	// The move stick: where a finger holds it, its base and its knob; else a
	// faint base where it is; the look's half named
	bool left = false;
	const vec4 faint(0.55f, 0.60f, 0.75f, 1.0f);
	for (const Finger& f : Fingers)
	{
		if (f.What != Kind::LeftStick)
			continue;
		left = true;
		float bx = f.CX * width, by = f.CY * height, range = StickRange * height;
		Ring(r, bx, by, range, idle, 48);
		float dx = (f.X - f.CX) * width, dy = (f.Y - f.CY) * height, len = std::sqrt(dx * dx + dy * dy);
		if (len > range)
		{
			dx *= range / len;
			dy *= range / len;
		}
		Ring(r, bx + dx, by + dy, range * 0.4f, held);
	}
	if (!left)
	{
		Ring(r, 0.20f * width, 0.74f * height, StickRange * height, faint, 48);
		Label(r, "Move", 0.20f * width, 0.74f * height, StickRange * height * 0.35f, faint);
	}
	Label(r, "Look", 0.58f * width, 0.55f * height, StickRange * height * 0.30f, vec4(0.40f, 0.44f, 0.55f, 1.0f));
}

void TouchPad::TakeLook(int& dx, int& dy)
{
	std::lock_guard<std::mutex> guard(Lock);
	dx = (int)LookX;
	dy = (int)LookY;
	LookX -= dx;
	LookY -= dy;
}
