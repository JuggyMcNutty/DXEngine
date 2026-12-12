#include "sdl2_display_window.h"
#include <stdexcept>
#include <vector>
#include <string>
#include <SDL2/SDL_vulkan.h>
#include <cstring>
#include <cmath>
#include "dxwidgets/core/image.h"

Uint32 SDL2DisplayWindow::PaintEventNumber = 0xffffffff;
bool SDL2DisplayWindow::ExitRunLoop;
bool SDL2DisplayWindow::GamepadKeyEmulation = true;
bool SDL2DisplayWindow::SimulatedKeys[SDL_NUM_SCANCODES];
bool SDL2DisplayWindow::SimulatedNumLock = true;
bool SDL2DisplayWindow::SimulatedCapsLock = false;
std::string SDL2DisplayWindow::SimulatedLayout;
InputKey SDL2DisplayWindow::PressedAs[SDL_NUM_SCANCODES];
std::unordered_map<int, SDL2DisplayWindow*> SDL2DisplayWindow::WindowList;

// The GL context's version and profile: ES 3.1 (the shaders are GLSL ES
// 3.10, sampler layout(binding) being 3.10's; a 3.2 driver gives its 3.2
// context) or desktop 4.2 core (GLSL 4.20)
static void SetGLContextAttributes(bool es)
{
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, es ? 3 : 4);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 1 : 2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
}

SDL2DisplayWindow::SDL2DisplayWindow(DisplayWindowHost* windowHost, WidgetType type, SDL2DisplayWindow* owner, RenderAPI renderAPI, double uiscale) : WindowHost(windowHost), UIScale(uiscale)
{
	m_GLIsES = renderAPI == RenderAPI::GLES;

	// A GL window's attributes before it is made: SDL chooses a Wayland or
	// KMSDRM window's EGL config as it makes the window, by the profile then
	// in force, with EGL_OPENGL_ES3_BIT for ES 3, and makes the context on
	// that config, X11's visual alike (as SDL3's tree does; SDL2's by its)
	if (renderAPI == RenderAPI::OpenGL || renderAPI == RenderAPI::GLES)
		SetGLContextAttributes(m_GLIsES);

	// The panel's pixels on a scaled display, as the SDL3 window asks
	// (HIGH_PIXEL_DENSITY): under SDL2's Wayland driver the drawable is the
	// pixels, the window's size points; under X11 and KMSDRM both are pixels
	// (bugs.md WIN.56)
	unsigned int flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
	if (renderAPI == RenderAPI::Vulkan)
		flags |= SDL_WINDOW_VULKAN;
	else if (renderAPI == RenderAPI::OpenGL || renderAPI == RenderAPI::GLES)
		flags |= SDL_WINDOW_OPENGL;
	if (type == WidgetType::Popup)
		flags |= SDL_WINDOW_BORDERLESS;

	if (renderAPI == RenderAPI::Vulkan || renderAPI == RenderAPI::OpenGL || renderAPI == RenderAPI::GLES)
	{
		Handle.window = SDL_CreateWindow("", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 320, 200, flags);
		if (!Handle.window)
			throw std::runtime_error(std::string("Unable to create SDL window:") + SDL_GetError());
	}
	else
	{
		int result = SDL_CreateWindowAndRenderer(320, 200, flags, &Handle.window, &RendererHandle);
		if (result != 0)
			throw std::runtime_error(std::string("Unable to create SDL window:") + SDL_GetError());
	}

	WindowList[SDL_GetWindowID(Handle.window)] = this;
}

SDL2DisplayWindow::~SDL2DisplayWindow()
{
	UnlockCursor();

	WindowList.erase(WindowList.find(SDL_GetWindowID(Handle.window)));

	if (BackBufferTexture)
	{
		SDL_DestroyTexture(BackBufferTexture);
		BackBufferTexture = nullptr;
	}

	if (m_GLContext)
	{
		SDL_GL_DeleteContext(m_GLContext);
		m_GLContext = nullptr;
	}

	if (RendererHandle)
		SDL_DestroyRenderer(RendererHandle);
	SDL_DestroyWindow(Handle.window);
	RendererHandle = nullptr;
	Handle.window = nullptr;
}

std::vector<std::string> SDL2DisplayWindow::GetVulkanInstanceExtensions()
{
	unsigned int extCount = 0;
	SDL_Vulkan_GetInstanceExtensions(Handle.window, &extCount, nullptr);
	std::vector<const char*> extNames(extCount);
	SDL_Vulkan_GetInstanceExtensions(Handle.window, &extCount, extNames.data());

	std::vector<std::string> result;
	result.reserve(extNames.size());
	for (const char* ext : extNames)
		result.emplace_back(ext);
	return result;
}

VkSurfaceKHR SDL2DisplayWindow::CreateVulkanSurface(VkInstance instance)
{
	VkSurfaceKHR surfaceHandle = {};
	if (SDL_Vulkan_CreateSurface(Handle.window, instance, &surfaceHandle) != SDL_TRUE)
		throw std::runtime_error("Could not create vulkan surface");
	return surfaceHandle;
}

void SDL2DisplayWindow::SetWindowTitle(const std::string& text)
{
	SDL_SetWindowTitle(Handle.window, text.c_str());
}

// SDL2 takes one icon: the 32x32, or else the largest. SDL keeps its own copy.
void SDL2DisplayWindow::SetWindowIcon(const std::vector<std::shared_ptr<Image>>& images)
{
	const Image* image = nullptr;
	for (const auto& i : images)
	{
		if (!image || (image->GetWidth() != 32 && (i->GetWidth() == 32 || i->GetWidth() > image->GetWidth())))
			image = i.get();
	}
	if (!image)
		return;

	Uint32 format = image->GetFormat() == ImageFormat::B8G8R8A8 ? SDL_PIXELFORMAT_BGRA32 : SDL_PIXELFORMAT_RGBA32;
	SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(image->GetData(), image->GetWidth(), image->GetHeight(), 32, image->GetWidth() * 4, format);
	if (!surface)
		return;
	SDL_SetWindowIcon(Handle.window, surface);
	SDL_FreeSurface(surface);
}

void SDL2DisplayWindow::SetClientFrame(const Rect& box)
{
	// Is there a way to set both in one call?

	double uiscale = UIScale;   // SDL's units per DIP (GetDpiScale)
	int x = (int)std::round(box.x * uiscale);
	int y = (int)std::round(box.y * uiscale);
	int w = (int)std::round(box.width * uiscale);
	int h = (int)std::round(box.height * uiscale);

	SDL_SetWindowSize(Handle.window, w, h);
	SDL_SetWindowPosition(Handle.window, x, y);
	placed = true;
}

void SDL2DisplayWindow::SetClientSize(const Size& size)
{
	double uiscale = UIScale;   // SDL's units per DIP (GetDpiScale)
	SDL_SetWindowSize(Handle.window, (int)std::round(size.width * uiscale), (int)std::round(size.height * uiscale));
	// Never placed: in the middle of the display, as it was made, for its
	// size now
	if (!placed)
		SDL_SetWindowPosition(Handle.window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void SDL2DisplayWindow::Show()
{
	SDL_ShowWindow(Handle.window);
}

void SDL2DisplayWindow::ShowFullscreen()
{
	// A maximized window is restored first: SDL brings a window back from
	// full screen maximized as it went, which the game's window would take
	// as Maximize again (OnWindowEvent)
	if (SDL_GetWindowFlags(Handle.window) & SDL_WINDOW_MAXIMIZED)
		SDL_RestoreWindow(Handle.window);
#ifdef DXE_SDL2_BORDERLESS_FULLSCREEN
	// Not SDL_SetWindowFullscreen: on some vendor SDL2 builds (the Smart
	// Pro's mali backend) switching a GL window to fullscreen deadlocks --
	// the EGL surface recreation the switch waits on never completes --
	// where a Vulkan window switches fine. FULLSCREEN_DESKTOP is borderless
	// cover at the desktop's size anyway; do exactly that by hand, every
	// step on the still-hidden window (hidden resizes are safe on that
	// backend), and show it last.
	SDL_SetWindowBordered(Handle.window, SDL_FALSE);
	int idx = SDL_GetWindowDisplayIndex(Handle.window);
	SDL_Rect bounds;
	if (idx >= 0 && SDL_GetDisplayBounds(idx, &bounds) == 0)
	{
		SDL_SetWindowPosition(Handle.window, bounds.x, bounds.y);
		SDL_SetWindowSize(Handle.window, bounds.w, bounds.h);
	}
	SDL_ShowWindow(Handle.window);
#else
	SDL_ShowWindow(Handle.window);
	ApplyFullscreen();
#endif
	isFullscreen = true;
}

// The mode full screen takes: the display's nearest to the size, or the
// desktop's (FULLSCREEN_DESKTOP). The borderless build keeps the desktop's.
void SDL2DisplayWindow::SetFullscreenMode(int width, int height)
{
	fullscreenWidth = width;
	fullscreenHeight = height;
#ifndef DXE_SDL2_BORDERLESS_FULLSCREEN
	if (isFullscreen)
		ApplyFullscreen();
#endif
}

void SDL2DisplayWindow::ApplyFullscreen()
{
	if (fullscreenWidth > 0 && fullscreenHeight > 0)
	{
		int display = SDL_GetWindowDisplayIndex(Handle.window);
		SDL_DisplayMode want = {};
		want.w = fullscreenWidth;
		want.h = fullscreenHeight;
		SDL_DisplayMode closest = {};
		if (display >= 0 && SDL_GetClosestDisplayMode(display, &want, &closest))
		{
			SDL_SetWindowDisplayMode(Handle.window, &closest);
			SDL_SetWindowFullscreen(Handle.window, SDL_WINDOW_FULLSCREEN);
			return;
		}
	}
	SDL_SetWindowFullscreen(Handle.window, SDL_WINDOW_FULLSCREEN_DESKTOP);
}

void SDL2DisplayWindow::ShowMaximized()
{
	SDL_ShowWindow(Handle.window);
	SDL_MaximizeWindow(Handle.window);
}

void SDL2DisplayWindow::ShowMinimized()
{
	SDL_ShowWindow(Handle.window);
	SDL_MinimizeWindow(Handle.window);
}

void SDL2DisplayWindow::ShowNormal()
{
#ifdef DXE_SDL2_BORDERLESS_FULLSCREEN
	// Leaving fullscreen never goes through SDL_SetWindowFullscreen either
	// (the same vendor deadlock, and our fullscreen was borderless).
	if (isFullscreen)
		SDL_SetWindowBordered(Handle.window, SDL_TRUE);
	SDL_ShowWindow(Handle.window);
#else
	SDL_ShowWindow(Handle.window);
	SDL_SetWindowFullscreen(Handle.window, 0);
#endif
	// Not maximized either, as Win32's normal window
	if (SDL_GetWindowFlags(Handle.window) & SDL_WINDOW_MAXIMIZED)
		SDL_RestoreWindow(Handle.window);
	isFullscreen = false;
}

void SDL2DisplayWindow::SetWindowResizable(bool enable)
{
	SDL_SetWindowResizable(Handle.window, enable ? SDL_TRUE : SDL_FALSE);
}

// The window's own area, in SDL's units: the pixels over the drawable's
// pixels per unit, 1 on X11 and KMSDRM
void SDL2DisplayWindow::SetWindowMinSize(int width, int height)
{
	int w = 0, h = 0;
	SDL_GetWindowSize(Handle.window, &w, &h);
	int pixels = GetPixelWidth();
	double density = w > 0 && pixels > 0 ? (double)pixels / w : 1.0;
	SDL_SetWindowMinimumSize(Handle.window, (int)std::ceil(width / density), (int)std::ceil(height / density));
}

void SDL2DisplayWindow::SetWindowMaxSize(int width, int height)
{
	SDL_SetWindowMaximumSize(Handle.window, width, height);
}

bool SDL2DisplayWindow::IsWindowFullscreen()
{
	return isFullscreen;
}

void SDL2DisplayWindow::Hide()
{
	SDL_HideWindow(Handle.window);
}

void SDL2DisplayWindow::Activate()
{
	SDL_RaiseWindow(Handle.window);
}

void SDL2DisplayWindow::ShowCursor(bool enable)
{
	SDL_ShowCursor(enable);
}

// The keyboard locked to the program: no text input, as SDL3's window. SDL2's
// text input is not a window's but SDL's, on or off for every window, so a
// window's lock is its own and is set on SDL only while no other window has
// the keyboard, and again as it takes it (OnWindowEvent): the game window's
// lock in play leaves a property window's typing on (bugs.md WIN.41). A
// video driver that gives no window the keyboard has it set as asked.
void SDL2DisplayWindow::LockKeyboard()
{
	KeyboardLocked = true;
	ApplyTextInput();
}

void SDL2DisplayWindow::UnlockKeyboard()
{
	KeyboardLocked = false;
	ApplyTextInput();
}

void SDL2DisplayWindow::ApplyTextInput()
{
	SDL_Window* focus = SDL_GetKeyboardFocus();
	if (focus && focus != Handle.window)
		return;
	if (KeyboardLocked)
		SDL_StopTextInput();
	else
		SDL_StartTextInput();
}

void SDL2DisplayWindow::LockCursor()
{
	// Locked, the motion is the view's (OnMouseMotion); relative mode asked
	// again at each call until SDL grants it, the first refusal logged, as
	// SDL3's window (bugs.md WIN.50)
	CursorLocked = true;
	if (!RelativeModeOn)
	{
		RelativeModeOn = SDL_SetRelativeMouseMode(SDL_TRUE) == 0;
		if (!RelativeModeOn && !RelativeModeRefusalSaid)
		{
			RelativeModeRefusalSaid = true;
			DisplayBackend::AddMessage(std::string("Window: SDL refused relative mouse mode, the pointer not held: ") + SDL_GetError());
		}
	}
}

void SDL2DisplayWindow::UnlockCursor()
{
	if (CursorLocked)
	{
		SDL_SetRelativeMouseMode(SDL_FALSE);
		CursorLocked = false;
		RelativeModeOn = false;
	}
}

void SDL2DisplayWindow::CaptureMouse()
{
}

void SDL2DisplayWindow::ReleaseMouseCapture()
{
}

void SDL2DisplayWindow::SetCursor(StandardCursor cursor, std::shared_ptr<CustomCursor> custom)
{
}

void SDL2DisplayWindow::Update()
{
	SDL_Event event = {};
	event.type = PaintEventNumber;
	event.user.windowID = SDL_GetWindowID(Handle.window);
	SDL_PushEvent(&event);
}

bool SDL2DisplayWindow::GetKeyState(InputKey key)
{
	int numkeys = 0;
	const Uint8* state = SDL_GetKeyboardState(&numkeys);
	if (!state) return false;

	// A timeline's key (SimulateKey) is an event SDL's own state never
	// sees: it counts as down from its press to its release
	auto down = [&](SDL_Scancode index) { return (index < numkeys && state[index] != 0) || (index < SDL_NUM_SCANCODES && SimulatedKeys[index]); };
	// Either side's, as Windows' state of VK_SHIFT, VK_CONTROL and VK_MENU.
	// A mouse button's SDL's own, as Windows' of VK_LBUTTON and the others.
	switch (key)
	{
	case InputKey::Shift: return down(SDL_SCANCODE_LSHIFT) || down(SDL_SCANCODE_RSHIFT);
	case InputKey::Ctrl: return down(SDL_SCANCODE_LCTRL) || down(SDL_SCANCODE_RCTRL);
	case InputKey::Alt: return down(SDL_SCANCODE_LALT) || down(SDL_SCANCODE_RALT);
	case InputKey::LeftMouse: return (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) != 0;
	case InputKey::RightMouse: return (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) != 0;
	case InputKey::MiddleMouse: return (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_MMASK) != 0;
	// A side's own code by its place, as before
	case InputKey::LShift: case InputKey::RShift: case InputKey::LControl: case InputKey::RControl:
		return down(InputKeyToScancode(key));
	default: break;
	}
	// Any other key: is a key held that a press names so? By the name its
	// press had, or would have now (KeyEventToInputKey: the layout's
	// family, Num Lock), as Windows' state of a virtual key is its layout's:
	// asked by its place alone, on AZERTY a held A would answer for Q.
	for (int index = 0; index < SDL_NUM_SCANCODES; index++)
	{
		if (!down((SDL_Scancode)index))
			continue;
		InputKey name = PressedAs[index];
		if (name == InputKey::None)
		{
			SDL_KeyboardEvent press = {};
			press.keysym.scancode = (SDL_Scancode)index;
			press.keysym.mod = (Uint16)SDL_GetModState();
			name = KeyEventToInputKey(press);
		}
		if (name == key)
			return true;
	}
	return false;
}

Rect SDL2DisplayWindow::GetClientFrame() const
{
	int x = 0;
	int y = 0;
	int w = 0;
	int h = 0;
	double uiscale = UIScale;   // SDL's units per DIP (GetDpiScale)
	SDL_GetWindowPosition(Handle.window, &x, &y);
	SDL_GetWindowSize(Handle.window, &w, &h);
	return Rect::xywh(x / uiscale, y / uiscale, w / uiscale, h / uiscale);
}

Point SDL2DisplayWindow::MapFromGlobal(const Point& pos) const
{
	int x = 0;
	int y = 0;
	double uiscale = UIScale;   // SDL's units per DIP (GetDpiScale)
	SDL_GetWindowPosition(Handle.window, &x, &y);
	return Point(pos.x - x / uiscale, pos.y - y / uiscale);
}

Point SDL2DisplayWindow::MapToGlobal(const Point& pos) const
{
	int x = 0;
	int y = 0;
	double uiscale = UIScale;   // SDL's units per DIP (GetDpiScale)
	SDL_GetWindowPosition(Handle.window, &x, &y);
	return Point(pos.x + x / uiscale, pos.y + y / uiscale);
}

Size SDL2DisplayWindow::GetClientSize() const
{
	int w = 0;
	int h = 0;
	double uiscale = UIScale;   // SDL's units per DIP (GetDpiScale)
	SDL_GetWindowSize(Handle.window, &w, &h);
	return Size(w / uiscale, h / uiscale);
}

int SDL2DisplayWindow::GetPixelWidth() const
{
	int w = 0;
	int h = 0;
	if (RendererHandle)
		SDL_GetRendererOutputSize(RendererHandle, &w, &h);
	else
		SDL_GL_GetDrawableSize(Handle.window, &w, &h);
	return w;
}

int SDL2DisplayWindow::GetPixelHeight() const
{
	int w = 0;
	int h = 0;
	if (RendererHandle)
		SDL_GetRendererOutputSize(RendererHandle, &w, &h);
	else
		SDL_GL_GetDrawableSize(Handle.window, &w, &h);
	return h;
}

// The pixels per DIP: SDL's units per DIP (UIScale, which X11's Xft.dpi gives:
// SDL2 doesn't really support this properly, SDL_GetDisplayDPI returning the
// wrong information according to the docs; see the SDL2DisplayBackend
// constructor) times the drawable's pixels per unit under SDL2's Wayland
// driver, the display's scale; any other driver's are taken as 1, as SDL2's
// X11 and KMSDRM drivers have them, a vendor's driver's drawable left unread
double SDL2DisplayWindow::GetDpiScale() const
{
	const char* driver = SDL_GetCurrentVideoDriver();
	if (!driver || strcmp(driver, "wayland") != 0)
		return UIScale;
	int w = 0, h = 0;
	SDL_GetWindowSize(Handle.window, &w, &h);
	int pixels = GetPixelWidth();
	double density = w > 0 && pixels > 0 ? (double)pixels / w : 1.0;
	return UIScale * density;
}

void SDL2DisplayWindow::PresentBitmap(int width, int height, const uint32_t* pixels)
{
	if (!RendererHandle)
		return;

	if (!BackBufferTexture || BackBufferWidth != width || BackBufferHeight != height)
	{
		if (BackBufferTexture)
		{
			SDL_DestroyTexture(BackBufferTexture);
			BackBufferTexture = nullptr;
		}

		BackBufferTexture = SDL_CreateTexture(RendererHandle, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);
		if (!BackBufferTexture)
			return;
		// Copied as it is: the format's alpha would otherwise blend it
		// over what the renderer last drew
		SDL_SetTextureBlendMode(BackBufferTexture, SDL_BLENDMODE_NONE);

		BackBufferWidth = width;
		BackBufferHeight = height;
	}

	int destpitch = 0;
	void* dest = nullptr;
	int result = SDL_LockTexture(BackBufferTexture, nullptr, &dest, &destpitch);
	if (result != 0) return;
	for (int y = 0; y < height; y++)
	{
		const void* sline = pixels + y * width;
		void* dline = (uint8_t*)dest + y * destpitch;
		memcpy(dline, sline, width << 2);
	}
	SDL_UnlockTexture(BackBufferTexture);

	SDL_RenderCopy(RendererHandle, BackBufferTexture, nullptr, nullptr);
	SDL_RenderPresent(RendererHandle);
}

void SDL2DisplayWindow::SetBitmapSwapInterval(int interval)
{
	if (RendererHandle)
		SDL_RenderSetVSync(RendererHandle, interval);
}

void SDL2DisplayWindow::SetBorderColor(uint32_t rgba8)
{
	// SDL doesn't have this
}

void SDL2DisplayWindow::SetCaptionColor(uint32_t rgba8)
{
	// SDL doesn't have this
}

void SDL2DisplayWindow::SetCaptionTextColor(uint32_t rgba8)
{
	// SDL doesn't have this
}

std::string SDL2DisplayWindow::GetClipboardText()
{
	char* buffer = SDL_GetClipboardText();
	if (!buffer)
		return {};
	std::string text = buffer;
	SDL_free(buffer);
	return text;
}

void SDL2DisplayWindow::SetClipboardText(const std::string& text)
{
	SDL_SetClipboardText(text.c_str());
}

void SDL2DisplayWindow::ProcessEvents()
{
	SDL_Event event;
	while (SDL_PollEvent(&event) != 0)
	{
		DispatchEvent(event);
	}
}

void SDL2DisplayWindow::RunLoop()
{
	ExitRunLoop = false;
	while (!ExitRunLoop)
	{
		SDL_Event event = {};
		int result = SDL_WaitEvent(&event);
		if (result == 1)
			DispatchEvent(event); // Silently ignore if it fails and pray it doesn't busy loop, because SDL and Linux utterly sucks!
	}
}

void SDL2DisplayWindow::ExitLoop()
{
	ExitRunLoop = true;
}

std::unordered_map<void *, std::function<void()>> SDL2DisplayWindow::Timers;
std::unordered_map<void *, void *> SDL2DisplayWindow::TimerHandles;
std::mutex SDL2DisplayWindow::TimersMutex;
unsigned long SDL2DisplayWindow::TimerIDs = 0;
Uint32 TimerEventID = SDL_RegisterEvents(1);

// On SDL's timer thread: Timers looked at under the lock the main thread
// changes it under
Uint32 SDL2DisplayWindow::ExecTimer(Uint32 interval, void* execID)
{
	{
		std::lock_guard<std::mutex> lock(TimersMutex);
		// cancel event and stop loop if function not found
		if (Timers.find(execID) == Timers.end())
			return 0;
	}

	SDL_Event timerEvent;
	SDL_zero(timerEvent);

	timerEvent.user.type = TimerEventID;
	timerEvent.user.data1 = execID;

	SDL_PushEvent(&timerEvent);

	return interval;
}

void* SDL2DisplayWindow::StartTimer(int timeoutMilliseconds, std::function<void()> onTimer)
{
	void* execID = (void*)(uintptr_t)++TimerIDs;
	// The function in place first: the timer can go off before SDL_AddTimer returns
	{
		std::lock_guard<std::mutex> lock(TimersMutex);
		Timers.insert({execID, onTimer});
	}
	void* id = (void*)(uintptr_t)SDL_AddTimer(timeoutMilliseconds, SDL2DisplayWindow::ExecTimer, execID);

	std::lock_guard<std::mutex> lock(TimersMutex);
	if (!id)
	{
		Timers.erase(execID);
		return id;
	}
	TimerHandles.insert({id, execID});

	return id;
}

void SDL2DisplayWindow::StopTimer(void* timerID)
{
	SDL_RemoveTimer((SDL_TimerID)(uintptr_t)timerID);

	std::lock_guard<std::mutex> lock(TimersMutex);
	auto execID = TimerHandles.find(timerID);
	if (execID == TimerHandles.end())
		return;

	Timers.erase(execID->second);
	TimerHandles.erase(execID);
}

SDL2DisplayWindow* SDL2DisplayWindow::FindEventWindow(const SDL_Event& event)
{
	static int windowID;

	switch (event.type)
	{
	case SDL_WINDOWEVENT:          windowID = event.window.windowID; break;
	case SDL_TEXTINPUT:            windowID = event.text.windowID;   break;
	case SDL_KEYUP:                windowID = event.key.windowID;    break;
	case SDL_KEYDOWN:              windowID = event.key.windowID;    break;
	case SDL_MOUSEBUTTONUP:        windowID = event.button.windowID; break;
	case SDL_MOUSEBUTTONDOWN:      windowID = event.button.windowID; break;
	case SDL_MOUSEWHEEL:           windowID = event.wheel.windowID;  break;
	case SDL_MOUSEMOTION:          windowID = event.motion.windowID; break;
	case SDL_CONTROLLERBUTTONUP:   break; // use last event
	case SDL_CONTROLLERBUTTONDOWN: break; // use last event
	default:
		if (event.type == PaintEventNumber) windowID = event.user.windowID;
		else return nullptr;
	}

	auto it = WindowList.find(windowID);
	return it != WindowList.end() ? it->second : nullptr;
}

void SDL2DisplayWindow::DispatchEvent(const SDL_Event& event)
{
	// timers are created in a non-window context
	if (event.type == TimerEventID)
		return OnTimerEvent(event.user);

	// Posted by SDL's own SIGTERM and SIGINT handlers, installed where the
	// engine's is not (the crash report window): every window closes, as
	// a closed window does. Ignored, the window outlived the signal.
	if (event.type == SDL_QUIT)
	{
		std::vector<SDL2DisplayWindow*> windows;
		for (auto& it : WindowList)
			windows.push_back(it.second);
		for (SDL2DisplayWindow* w : windows)
			for (auto& it : WindowList)
				if (it.second == w)
				{
					w->WindowHost->OnWindowClose();
					break;
				}
		return;
	}

	SDL2DisplayWindow* window = FindEventWindow(event);
	if (!window) return;

	static bool dropJoyDown, joyDown, keyDown;
	static unsigned long eventFrame = 0;

	// A pad button and a key down within the same 10 ms are one press sent
	// twice; the pad's is dropped for those 10 ms only
	if (eventFrame != event.common.timestamp / 10) // millis / 10
	{
		eventFrame = event.common.timestamp / 10;
		dropJoyDown = joyDown = keyDown = false;
	}

	if (!GamepadKeyEmulation && (event.type == SDL_CONTROLLERBUTTONDOWN || event.type == SDL_CONTROLLERBUTTONUP))
		return;

	if (event.type == SDL_CONTROLLERBUTTONDOWN) joyDown = true;
	if (event.type == SDL_KEYDOWN) keyDown = true;
	if (joyDown && keyDown) dropJoyDown = true;

	// steamdeck desktop mode fires double events
	if (dropJoyDown && event.type == SDL_CONTROLLERBUTTONDOWN) return;

	switch (event.type)
	{
	case SDL_WINDOWEVENT:          window->OnWindowEvent    (event.window);  break;
	case SDL_TEXTINPUT:            window->OnTextInput      (event.text);    break;
	case SDL_KEYUP:                window->OnKeyUp          (event.key);     break;
	case SDL_KEYDOWN:              window->OnKeyDown        (event.key);     break;
	case SDL_MOUSEBUTTONUP:        window->OnMouseButtonUp  (event.button);  break;
	case SDL_MOUSEBUTTONDOWN:      window->OnMouseButtonDown(event.button);  break;
	case SDL_MOUSEWHEEL:           window->OnMouseWheel     (event.wheel);   break;
	case SDL_MOUSEMOTION:          window->OnMouseMotion    (event.motion);  break;
	case SDL_CONTROLLERBUTTONUP:   window->OnJoyButtonUp    (event.cbutton); break;
	case SDL_CONTROLLERBUTTONDOWN: window->OnJoyButtonDown  (event.cbutton); break;
	default:
		if (event.type == PaintEventNumber) window->OnPaintEvent();
	}
}

void SDL2DisplayWindow::OnWindowEvent(const SDL_WindowEvent& event)
{
#ifndef DXE_SDL2_BORDERLESS_FULLSCREEN
	// Full screen set or left by the compositor too, which SDL2's Wayland
	// driver takes into the window's flags, not only by ShowFullscreen and
	// ShowNormal, which set the flags as they go; SDL2 has no event of its
	// own for it (bugs.md WIN.51). The borderless build's full screen is not
	// SDL's: its own flag alone.
	isFullscreen = (SDL_GetWindowFlags(Handle.window) & SDL_WINDOW_FULLSCREEN) != 0;
#endif
	switch (event.event)
	{
		case SDL_WINDOWEVENT_CLOSE:
			WindowHost->OnWindowClose();
			break;

		// A size's change alone, not a move, as the original's window takes
		// WM_SIZE and no WM_MOVE (bugs.md WIN.57)
		case SDL_WINDOWEVENT_SIZE_CHANGED:
		case SDL_WINDOWEVENT_RESIZED:
			WindowHost->OnWindowGeometryChanged();
			break;

		case SDL_WINDOWEVENT_SHOWN:
		case SDL_WINDOWEVENT_EXPOSED:
			WindowHost->OnWindowPaint();
			break;

		case SDL_WINDOWEVENT_FOCUS_GAINED:
			ApplyTextInput();
			WindowHost->OnWindowActivated();
			break;

		case SDL_WINDOWEVENT_FOCUS_LOST:
			WindowHost->OnWindowDeactivated();
			break;

		case SDL_WINDOWEVENT_MAXIMIZED:
			// Maximize, which SDL tells of once the window is maximized: the
			// host's to take, as SDL3's window has it (SDL3DisplayWindow::
			// OnWindowEvent), never in full screen
			if (!isFullscreen)
				WindowHost->OnWindowMaximize();
			break;

		case SDL_WINDOWEVENT_NONE:
		case SDL_WINDOWEVENT_MOVED:
		case SDL_WINDOWEVENT_HIDDEN:
		case SDL_WINDOWEVENT_MINIMIZED:
		case SDL_WINDOWEVENT_RESTORED:
		case SDL_WINDOWEVENT_ENTER:
		case SDL_WINDOWEVENT_LEAVE:
		case SDL_WINDOWEVENT_TAKE_FOCUS:
		case SDL_WINDOWEVENT_HIT_TEST:
		case SDL_WINDOWEVENT_ICCPROF_CHANGED:
		case SDL_WINDOWEVENT_DISPLAY_CHANGED:
			// nope
			break;
	}
}

void SDL2DisplayWindow::OnTextInput(const SDL_TextInputEvent& event)
{
	WindowHost->OnWindowKeyChar(event.text);
}

void SDL2DisplayWindow::OnJoyButtonUp(const SDL_ControllerButtonEvent& event)
{
	WindowHost->OnWindowKeyUp(GameControllerButtonToInputKey((SDL_GameControllerButton)event.button));
}

void SDL2DisplayWindow::OnJoyButtonDown(const SDL_ControllerButtonEvent& event)
{
	WindowHost->OnWindowKeyDown(GameControllerButtonToInputKey((SDL_GameControllerButton)event.button));
}

// A shift, control or alt is its name for both sides alone, as the
// original's window key message names it (WM_KEYDOWN's virtual key, WinDrv.dll
// 0x1110a2a9): its side's own code, which the original's poll presses only
// at an input reset, a key held then (0x11109853-0x111098c2), is never
// pressed (dx-reverse-info/windrv-dll.md, the keys; bugs.md ENG.37).
void SDL2DisplayWindow::OnKeyUp(const SDL_KeyboardEvent& event)
{
	// SDL lets go of every key it holds as the window loses the keyboard, a
	// release each, before its news of the loss. No release reaches the
	// original's window at a focus loss, its input reset there: the host is
	// told of the loss first and those releases are not passed on (bugs.md
	// ENG.40). A timeline's key, which SDL's keyboard never held, is passed
	// on whatever the focus.
	if (event.keysym.unused != SimulatedKeyMark && SDL_GetKeyboardFocus() != Handle.window)
	{
		WindowHost->OnWindowDeactivated();
		PressedAs[event.keysym.scancode] = InputKey::None;
		return;
	}
	InputKey key = PressedAs[event.keysym.scancode];
	if (key == InputKey::None)
		key = KeyEventToInputKey(event);
	PressedAs[event.keysym.scancode] = InputKey::None;
	WindowHost->OnWindowKeyUp(key);
}

// A character typed with Alt held is SDL2's own text on Linux, its X11 and
// Wayland windows sending it as Windows' WM_SYSCHAR does the original's.
void SDL2DisplayWindow::OnKeyDown(const SDL_KeyboardEvent& event)
{
	InputKey key = PressedAs[event.keysym.scancode];
	if (!event.repeat || key == InputKey::None)
		PressedAs[event.keysym.scancode] = key = KeyEventToInputKey(event);
	WindowHost->OnWindowKeyDown(key);
}

// A key as the original's WinDrv names it: the Windows virtual-key code its
// key message carries, which is EInputKey's (dx-reverse-info/windrv-dll.md,
// the keys). Windows' code follows Num Lock and the layout: with Num Lock
// off the keypad's digits and point are the keys they move by (VK_CLEAR,
// Unknown0C, for 5); a typing key is named as the original's Wine names it
// (LayoutKeyName). Any other key by its place on a US keyboard.
InputKey SDL2DisplayWindow::KeyEventToInputKey(const SDL_KeyboardEvent& event)
{
	if (!(event.keysym.mod & KMOD_NUM))
	{
		switch (event.keysym.scancode)
		{
		case SDL_SCANCODE_KP_0:      return InputKey::Insert;
		case SDL_SCANCODE_KP_1:      return InputKey::End;
		case SDL_SCANCODE_KP_2:      return InputKey::Down;
		case SDL_SCANCODE_KP_3:      return InputKey::PageDown;
		case SDL_SCANCODE_KP_4:      return InputKey::Left;
		case SDL_SCANCODE_KP_5:      return InputKey::Unknown0C;
		case SDL_SCANCODE_KP_6:      return InputKey::Right;
		case SDL_SCANCODE_KP_7:      return InputKey::Home;
		case SDL_SCANCODE_KP_8:      return InputKey::Up;
		case SDL_SCANCODE_KP_9:      return InputKey::PageUp;
		case SDL_SCANCODE_KP_PERIOD: return InputKey::Delete;
		default: break;
		}
	}
	InputKey typing = LayoutKeyName(event.keysym.scancode);
	return typing != InputKey::None ? typing : ScancodeToInputKey(event.keysym.scancode);
}

// The typing keys -- a US keyboard's letters, digits and punctuation, the
// ISO key by the left Shift and an ABNT or JIS keyboard's own keys -- as
// Wine's X11 keyboard driver, the original's on Linux, names them
// (dlls/winex11.drv/keyboard.c, main_key_vkey_*): the layout's family told
// by what a few keys type -- AZERTY's A and Z, QWERTZ's Z and Y, Dvorak's O
// and E, Swedish's (and Finnish's) å, ö and ä, Brazilian ABNT's ç and [,
// Japanese 106's @ and : -- a QWERTY's keys by their places, as every other
// layout's are, each other family's by its table, the French, Dvorak and
// Swedish ones Windows' own. None for any other key.
InputKey SDL2DisplayWindow::LayoutKeyName(SDL_Scancode scancode)
{
	InputKey place;
	switch (scancode)
	{
	case SDL_SCANCODE_NONUSBACKSLASH:
	case SDL_SCANCODE_INTERNATIONAL1: place = InputKey::JoyZ; break;      // VK_OEM_102: ABNT's /?, JIS's ro too
	case SDL_SCANCODE_INTERNATIONAL3: place = InputKey::Backslash; break; // VK_OEM_5: JIS's yen
	case SDL_SCANCODE_NONUSHASH:      place = InputKey::Backslash; break;
	default:                          place = ScancodeToInputKey(scancode); break;
	}
	bool typing = (place >= InputKey::_0 && place <= InputKey::_9) || (place >= InputKey::A && place <= InputKey::Z) ||
		(place >= InputKey::Semicolon && place <= InputKey::Tilde) || (place >= InputKey::LeftBracket && place <= InputKey::SingleQuote) ||
		place == InputKey::JoyZ;
	if (!typing)
		return InputKey::None;

	auto at = [](SDL_Scancode s) { return SDL_GetKeyFromScancode(s); };
	std::string family = SimulatedLayout;
	if (family.empty())
	{
		if (at(SDL_SCANCODE_Q) == 'a' && at(SDL_SCANCODE_W) == 'z')
			family = "AZERTY";
		else if (at(SDL_SCANCODE_Y) == 'z' && at(SDL_SCANCODE_Z) == 'y')
			family = "QWERTZ";
		else if (at(SDL_SCANCODE_S) == 'o' && at(SDL_SCANCODE_D) == 'e')
			family = "Dvorak";
		else if (at(SDL_SCANCODE_LEFTBRACKET) == 0xe5 && at(SDL_SCANCODE_SEMICOLON) == 0xf6 && at(SDL_SCANCODE_APOSTROPHE) == 0xe4)
			family = "Swedish";
		else if (at(SDL_SCANCODE_SEMICOLON) == 0xe7 && at(SDL_SCANCODE_RIGHTBRACKET) == '[')
			family = "ABNT";
		else if (at(SDL_SCANCODE_LEFTBRACKET) == '@' && at(SDL_SCANCODE_APOSTROPHE) == ':')
			family = "JP106";
	}

	if (family == "QWERTZ")
	{
		switch (scancode)
		{
		case SDL_SCANCODE_Y:            return InputKey::Z;
		case SDL_SCANCODE_Z:            return InputKey::Y;
		default: break;
		}
	}
	else if (family == "AZERTY")
	{
		switch (scancode)
		{
		case SDL_SCANCODE_GRAVE:        return InputKey::SingleQuote;  // VK_OEM_7
		case SDL_SCANCODE_MINUS:        return InputKey::LeftBracket;  // VK_OEM_4
		case SDL_SCANCODE_Q:            return InputKey::A;
		case SDL_SCANCODE_W:            return InputKey::Z;
		case SDL_SCANCODE_LEFTBRACKET:  return InputKey::RightBracket; // VK_OEM_6
		case SDL_SCANCODE_RIGHTBRACKET: return InputKey::Semicolon;    // VK_OEM_1
		case SDL_SCANCODE_A:            return InputKey::Q;
		case SDL_SCANCODE_SEMICOLON:    return InputKey::M;
		case SDL_SCANCODE_APOSTROPHE:   return InputKey::Tilde;        // VK_OEM_3
		case SDL_SCANCODE_Z:            return InputKey::W;
		case SDL_SCANCODE_M:            return InputKey::Comma;
		case SDL_SCANCODE_COMMA:        return InputKey::Period;
		case SDL_SCANCODE_PERIOD:       return InputKey::Slash;        // VK_OEM_2
		case SDL_SCANCODE_SLASH:        return InputKey::UnknownDF;    // VK_OEM_8
		default: break;
		}
	}
	else if (family == "Swedish")
	{
		switch (scancode)
		{
		case SDL_SCANCODE_GRAVE:        return InputKey::Backslash;    // VK_OEM_5
		case SDL_SCANCODE_MINUS:        return InputKey::Equals;       // VK_OEM_PLUS
		case SDL_SCANCODE_EQUALS:       return InputKey::LeftBracket;  // VK_OEM_4
		case SDL_SCANCODE_LEFTBRACKET:  return InputKey::RightBracket; // VK_OEM_6
		case SDL_SCANCODE_RIGHTBRACKET: return InputKey::Semicolon;    // VK_OEM_1
		case SDL_SCANCODE_SEMICOLON:    return InputKey::Tilde;        // VK_OEM_3
		case SDL_SCANCODE_BACKSLASH:
		case SDL_SCANCODE_NONUSHASH:    return InputKey::Slash;        // VK_OEM_2
		case SDL_SCANCODE_SLASH:        return InputKey::Minus;
		default: break;
		}
	}
	else if (family == "ABNT")
	{
		switch (scancode)
		{
		case SDL_SCANCODE_APOSTROPHE:     return InputKey::UnknownDF;    // VK_OEM_8
		case SDL_SCANCODE_NONUSBACKSLASH: return InputKey::SingleQuote;  // VK_OEM_7
		default: break;
		}
	}
	else if (family == "JP106")
	{
		switch (scancode)
		{
		case SDL_SCANCODE_GRAVE:        return InputKey::JoyPovRight;  // Hankaku/Zenkaku, VK_DBE_SBCSCHAR
		case SDL_SCANCODE_EQUALS:       return InputKey::SingleQuote;  // VK_OEM_7
		case SDL_SCANCODE_LEFTBRACKET:  return InputKey::Tilde;        // VK_OEM_3
		case SDL_SCANCODE_RIGHTBRACKET: return InputKey::LeftBracket;  // VK_OEM_4
		case SDL_SCANCODE_SEMICOLON:    return InputKey::Equals;       // VK_OEM_PLUS
		case SDL_SCANCODE_APOSTROPHE:   return InputKey::Semicolon;    // VK_OEM_1
		case SDL_SCANCODE_BACKSLASH:
		case SDL_SCANCODE_NONUSHASH:    return InputKey::RightBracket; // VK_OEM_6
		default: break;
		}
	}
	else if (family == "Dvorak")
	{
		switch (scancode)
		{
		case SDL_SCANCODE_MINUS:        return InputKey::LeftBracket;
		case SDL_SCANCODE_EQUALS:       return InputKey::RightBracket;
		case SDL_SCANCODE_Q:            return InputKey::SingleQuote;
		case SDL_SCANCODE_W:            return InputKey::Comma;
		case SDL_SCANCODE_E:            return InputKey::Period;
		case SDL_SCANCODE_R:            return InputKey::P;
		case SDL_SCANCODE_T:            return InputKey::Y;
		case SDL_SCANCODE_Y:            return InputKey::F;
		case SDL_SCANCODE_U:            return InputKey::G;
		case SDL_SCANCODE_I:            return InputKey::C;
		case SDL_SCANCODE_O:            return InputKey::R;
		case SDL_SCANCODE_P:            return InputKey::L;
		case SDL_SCANCODE_LEFTBRACKET:  return InputKey::Slash;
		case SDL_SCANCODE_RIGHTBRACKET: return InputKey::Equals;
		case SDL_SCANCODE_S:            return InputKey::O;
		case SDL_SCANCODE_D:            return InputKey::E;
		case SDL_SCANCODE_F:            return InputKey::U;
		case SDL_SCANCODE_G:            return InputKey::I;
		case SDL_SCANCODE_H:            return InputKey::D;
		case SDL_SCANCODE_J:            return InputKey::H;
		case SDL_SCANCODE_K:            return InputKey::T;
		case SDL_SCANCODE_L:            return InputKey::N;
		case SDL_SCANCODE_SEMICOLON:    return InputKey::S;
		case SDL_SCANCODE_APOSTROPHE:   return InputKey::Minus;
		case SDL_SCANCODE_Z:            return InputKey::Semicolon;
		case SDL_SCANCODE_X:            return InputKey::Q;
		case SDL_SCANCODE_C:            return InputKey::J;
		case SDL_SCANCODE_V:            return InputKey::K;
		case SDL_SCANCODE_B:            return InputKey::X;
		case SDL_SCANCODE_N:            return InputKey::B;
		case SDL_SCANCODE_COMMA:        return InputKey::W;
		case SDL_SCANCODE_PERIOD:       return InputKey::V;
		case SDL_SCANCODE_SLASH:        return InputKey::Z;
		default: break;
		}
	}
	return place;
}



InputKey SDL2DisplayWindow::GetMouseButtonKey(const SDL_MouseButtonEvent& event)
{
	switch (event.button)
	{
		case SDL_BUTTON_LEFT: return InputKey::LeftMouse;
		case SDL_BUTTON_MIDDLE: return InputKey::MiddleMouse;
		case SDL_BUTTON_RIGHT: return InputKey::RightMouse;
		// case SDL_BUTTON_X1: return InputKey::XButton1;
		// case SDL_BUTTON_X2: return InputKey::XButton2;
		default: return InputKey::None;
	}
}

void SDL2DisplayWindow::OnMouseButtonUp(const SDL_MouseButtonEvent& event)
{
	InputKey key = GetMouseButtonKey(event);
	if (key != InputKey::None)
	{
		WindowHost->OnWindowMouseUp(GetMousePos(event), key);
	}
}

// A press is a double click as SDL counts its clicks, by its double-click
// time and radius: the second of a run, a third a press again, as Windows
// sends WM_LBUTTONDBLCLK in place of the second WM_LBUTTONDOWN (the Win32
// window's). The game's window takes a double click as a press
// (Engine::OnWindowMouseDoubleclick), the Advanced Options' and the file
// dialogs' trees and lists theirs.
void SDL2DisplayWindow::OnMouseButtonDown(const SDL_MouseButtonEvent& event)
{
	InputKey key = GetMouseButtonKey(event);
	if (key != InputKey::None)
	{
		if (event.clicks >= 2 && event.clicks % 2 == 0)
			WindowHost->OnWindowMouseDoubleclick(GetMousePos(event), key);
		else
			WindowHost->OnWindowMouseDown(GetMousePos(event), key);
	}
}

void SDL2DisplayWindow::OnMouseWheel(const SDL_MouseWheelEvent& event)
{
	int x = 0, y = 0;
	SDL_GetMouseState(&x, &y);
	double uiscale = UIScale;   // SDL's units per DIP (GetDpiScale)
	Point mousepos(x / uiscale, y / uiscale);

	if (event.y > 0)
		WindowHost->OnWindowMouseWheel(mousepos, InputKey::MouseWheelUp);
	else if (event.y < 0)
		WindowHost->OnWindowMouseWheel(mousepos, InputKey::MouseWheelDown);
}

void SDL2DisplayWindow::OnMouseMotion(const SDL_MouseMotionEvent& event)
{
	if (CursorLocked)
	{
		WindowHost->OnWindowRawMouseMove(event.xrel, event.yrel);
	}
	else
	{
		WindowHost->OnWindowMouseMove(GetMousePos(event));
	}
}

void SDL2DisplayWindow::OnPaintEvent()
{
	WindowHost->OnWindowPaint();
}

void SDL2DisplayWindow::OnTimerEvent(const SDL_UserEvent& event)
{
	// A copy is called: the function may stop its own timer, which drops the
	// one in Timers
	std::function<void()> func;
	{
		std::lock_guard<std::mutex> lock(TimersMutex);
		auto it = Timers.find(event.data1);

		// incase timer was cancelled before we get here
		if (it == Timers.end())
			return;
		func = it->second;
	}

	func();
}

void SDL2DisplayWindow::CreateGLContext()
{
	// Set again for the context, as the window was made with them, should
	// another window have been made since: SDL binds EGL_OPENGL_ES_API for
	// the ES profile as it makes the context
	SetGLContextAttributes(m_GLIsES);

	// A context lost on a GPU reset, which the GL device then reports
	// (bugs.md REN.80): SDL2's GLX and WGL paths pass it where the driver
	// lists their robustness extension, its EGL path (Wayland, KMSDRM, the
	// Smart Pro's) never, having no way to. Asked for this context alone:
	// SDL's attributes hold for every context it makes after.
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, SDL_GL_CONTEXT_RESET_LOSE_CONTEXT);
	m_GLContext = SDL_GL_CreateContext(Handle.window);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, SDL_GL_CONTEXT_RESET_NO_NOTIFICATION);
	// A driver that refuses a context lost on a reset: one with no reset
	// notification, as before, the GL device then reporting no reset
	if (!m_GLContext)
		m_GLContext = SDL_GL_CreateContext(Handle.window);
	// None is an error here, with SDL's reason, so the GL device fails at
	// its start and the engine falls back to the software device: the GL
	// loader on no context read a null extension string.
	if (!m_GLContext)
		throw std::runtime_error(std::string("Could not create an OpenGL context: ") + SDL_GetError());
}

void SDL2DisplayWindow::MakeGLContextCurrent()
{
	if (!m_GLContext)
		return;

	// Refused, as the X11 window's EGL refuses it: the GL device's start
	// fails here, named, not at a shader with an empty log
	if (SDL_GL_MakeCurrent(Handle.window, m_GLContext) != 0)
		throw std::runtime_error(std::string("Could not make the OpenGL context current: ") + SDL_GetError());
}

bool SDL2DisplayWindow::SetGLSwapInterval(int interval)
{
	// SDL's own answer: a refused interval (adaptive vsync where the driver
	// has none) lets the GL device fall back to a whole one
	return SDL_GL_SetSwapInterval(interval) == 0;
}

void SDL2DisplayWindow::SwapGLBuffers()
{
	SDL_GL_SwapWindow(Handle.window);
}

DisplayWindow::GLFuncPtr SDL2DisplayWindow::GetGLProcAddress(const char* name)
{
	return (GLFuncPtr)SDL_GL_GetProcAddress(name);
}

// A key by its place on a US keyboard, as Windows' virtual-key code names
// it there (KeyEventToInputKey).
InputKey SDL2DisplayWindow::ScancodeToInputKey(SDL_Scancode keycode)
{
	switch (keycode)
	{
		case SDL_SCANCODE_BACKSPACE:    return InputKey::Backspace;
		case SDL_SCANCODE_TAB:          return InputKey::Tab;
		case SDL_SCANCODE_CLEAR:        return InputKey::OEMClear;
		case SDL_SCANCODE_RETURN:       return InputKey::Enter;
		case SDL_SCANCODE_KP_ENTER:     return InputKey::Enter;
		case SDL_SCANCODE_LSHIFT:
		case SDL_SCANCODE_RSHIFT:       return InputKey::Shift;
		case SDL_SCANCODE_LCTRL:
		case SDL_SCANCODE_RCTRL:        return InputKey::Ctrl;
		case SDL_SCANCODE_LALT:
		case SDL_SCANCODE_RALT:         return InputKey::Alt;
		case SDL_SCANCODE_CAPSLOCK:     return InputKey::CapsLock;
		case SDL_SCANCODE_LGUI:         return InputKey::Unknown5B;   // VK_LWIN
		case SDL_SCANCODE_RGUI:         return InputKey::Unknown5C;   // VK_RWIN
		case SDL_SCANCODE_APPLICATION:
		case SDL_SCANCODE_MENU:         return InputKey::Unknown5D;   // VK_APPS
		case SDL_SCANCODE_PAUSE:        return InputKey::Pause;
		case SDL_SCANCODE_ESCAPE:       return InputKey::Escape;
		case SDL_SCANCODE_SPACE:        return InputKey::Space;
		case SDL_SCANCODE_END:          return InputKey::End;
		case SDL_SCANCODE_PAGEDOWN:     return InputKey::PageDown;
		case SDL_SCANCODE_HOME:         return InputKey::Home;
		case SDL_SCANCODE_PAGEUP:       return InputKey::PageUp;
		case SDL_SCANCODE_LEFT:         return InputKey::Left;
		case SDL_SCANCODE_UP:           return InputKey::Up;
		case SDL_SCANCODE_RIGHT:        return InputKey::Right;
		case SDL_SCANCODE_DOWN:         return InputKey::Down;
		case SDL_SCANCODE_SELECT:       return InputKey::Select;
		case SDL_SCANCODE_PRINTSCREEN:  return InputKey::PrintScrn;   // VK_SNAPSHOT
		case SDL_SCANCODE_EXECUTE:      return InputKey::Execute;
		case SDL_SCANCODE_INSERT:       return InputKey::Insert;
		case SDL_SCANCODE_DELETE:       return InputKey::Delete;
		case SDL_SCANCODE_HELP:         return InputKey::Help;
		case SDL_SCANCODE_0:            return InputKey::_0;
		case SDL_SCANCODE_1:            return InputKey::_1;
		case SDL_SCANCODE_2:            return InputKey::_2;
		case SDL_SCANCODE_3:            return InputKey::_3;
		case SDL_SCANCODE_4:            return InputKey::_4;
		case SDL_SCANCODE_5:            return InputKey::_5;
		case SDL_SCANCODE_6:            return InputKey::_6;
		case SDL_SCANCODE_7:            return InputKey::_7;
		case SDL_SCANCODE_8:            return InputKey::_8;
		case SDL_SCANCODE_9:            return InputKey::_9;
		case SDL_SCANCODE_A:            return InputKey::A;
		case SDL_SCANCODE_B:            return InputKey::B;
		case SDL_SCANCODE_C:            return InputKey::C;
		case SDL_SCANCODE_D:            return InputKey::D;
		case SDL_SCANCODE_E:            return InputKey::E;
		case SDL_SCANCODE_F:            return InputKey::F;
		case SDL_SCANCODE_G:            return InputKey::G;
		case SDL_SCANCODE_H:            return InputKey::H;
		case SDL_SCANCODE_I:            return InputKey::I;
		case SDL_SCANCODE_J:            return InputKey::J;
		case SDL_SCANCODE_K:            return InputKey::K;
		case SDL_SCANCODE_L:            return InputKey::L;
		case SDL_SCANCODE_M:            return InputKey::M;
		case SDL_SCANCODE_N:            return InputKey::N;
		case SDL_SCANCODE_O:            return InputKey::O;
		case SDL_SCANCODE_P:            return InputKey::P;
		case SDL_SCANCODE_Q:            return InputKey::Q;
		case SDL_SCANCODE_R:            return InputKey::R;
		case SDL_SCANCODE_S:            return InputKey::S;
		case SDL_SCANCODE_T:            return InputKey::T;
		case SDL_SCANCODE_U:            return InputKey::U;
		case SDL_SCANCODE_V:            return InputKey::V;
		case SDL_SCANCODE_W:            return InputKey::W;
		case SDL_SCANCODE_X:            return InputKey::X;
		case SDL_SCANCODE_Y:            return InputKey::Y;
		case SDL_SCANCODE_Z:            return InputKey::Z;
		case SDL_SCANCODE_KP_0:         return InputKey::NumPad0;
		case SDL_SCANCODE_KP_1:         return InputKey::NumPad1;
		case SDL_SCANCODE_KP_2:         return InputKey::NumPad2;
		case SDL_SCANCODE_KP_3:         return InputKey::NumPad3;
		case SDL_SCANCODE_KP_4:         return InputKey::NumPad4;
		case SDL_SCANCODE_KP_5:         return InputKey::NumPad5;
		case SDL_SCANCODE_KP_6:         return InputKey::NumPad6;
		case SDL_SCANCODE_KP_7:         return InputKey::NumPad7;
		case SDL_SCANCODE_KP_8:         return InputKey::NumPad8;
		case SDL_SCANCODE_KP_9:         return InputKey::NumPad9;
		case SDL_SCANCODE_KP_MULTIPLY:  return InputKey::GreyStar;
		case SDL_SCANCODE_KP_PLUS:      return InputKey::GreyPlus;
		case SDL_SCANCODE_SEPARATOR:    return InputKey::Separator;
		case SDL_SCANCODE_KP_MINUS:     return InputKey::GreyMinus;
		case SDL_SCANCODE_KP_PERIOD:    return InputKey::NumPadPeriod;
		case SDL_SCANCODE_KP_DIVIDE:    return InputKey::GreySlash;
		case SDL_SCANCODE_F1:           return InputKey::F1;
		case SDL_SCANCODE_F2:           return InputKey::F2;
		case SDL_SCANCODE_F3:           return InputKey::F3;
		case SDL_SCANCODE_F4:           return InputKey::F4;
		case SDL_SCANCODE_F5:           return InputKey::F5;
		case SDL_SCANCODE_F6:           return InputKey::F6;
		case SDL_SCANCODE_F7:           return InputKey::F7;
		case SDL_SCANCODE_F8:           return InputKey::F8;
		case SDL_SCANCODE_F9:           return InputKey::F9;
		case SDL_SCANCODE_F10:          return InputKey::F10;
		case SDL_SCANCODE_F11:          return InputKey::F11;
		case SDL_SCANCODE_F12:          return InputKey::F12;
		case SDL_SCANCODE_F13:          return InputKey::F13;
		case SDL_SCANCODE_F14:          return InputKey::F14;
		case SDL_SCANCODE_F15:          return InputKey::F15;
		case SDL_SCANCODE_F16:          return InputKey::F16;
		case SDL_SCANCODE_F17:          return InputKey::F17;
		case SDL_SCANCODE_F18:          return InputKey::F18;
		case SDL_SCANCODE_F19:          return InputKey::F19;
		case SDL_SCANCODE_F20:          return InputKey::F20;
		case SDL_SCANCODE_F21:          return InputKey::F21;
		case SDL_SCANCODE_F22:          return InputKey::F22;
		case SDL_SCANCODE_F23:          return InputKey::F23;
		case SDL_SCANCODE_F24:          return InputKey::F24;
		case SDL_SCANCODE_NUMLOCKCLEAR: return InputKey::NumLock;
		case SDL_SCANCODE_SCROLLLOCK:   return InputKey::ScrollLock;
		case SDL_SCANCODE_SEMICOLON:    return InputKey::Semicolon;
		case SDL_SCANCODE_EQUALS:       return InputKey::Equals;
		case SDL_SCANCODE_COMMA:        return InputKey::Comma;
		case SDL_SCANCODE_MINUS:        return InputKey::Minus;
		case SDL_SCANCODE_PERIOD:       return InputKey::Period;
		case SDL_SCANCODE_SLASH:        return InputKey::Slash;
		case SDL_SCANCODE_GRAVE:        return InputKey::Tilde;
		case SDL_SCANCODE_LEFTBRACKET:  return InputKey::LeftBracket;
		case SDL_SCANCODE_BACKSLASH:    return InputKey::Backslash;
		case SDL_SCANCODE_RIGHTBRACKET: return InputKey::RightBracket;
		case SDL_SCANCODE_APOSTROPHE:   return InputKey::SingleQuote;
		// Keys the original passes by their Windows codes too, none of
		// them EInputKey's by name (bugs.md WIN.57)
		case SDL_SCANCODE_INTERNATIONAL4: return InputKey::Unknown1C; // Henkan, VK_CONVERT
		case SDL_SCANCODE_INTERNATIONAL5: return InputKey::Unknown1D; // Muhenkan, VK_NONCONVERT
		case SDL_SCANCODE_LANG1:        return InputKey::LCommand;    // Hangul, VK_HANGUL (0x15)
		case SDL_SCANCODE_LANG2:        return InputKey::Unknown19;   // Hanja, VK_HANJA
		case SDL_SCANCODE_INTERNATIONAL2: return InputKey::JoyPovLeft; // Katakana/Hiragana, VK_DBE_HIRAGANA (0xF2), JoyPovLeft by name as the original's input names it
		case SDL_SCANCODE_KP_EQUALS:    return InputKey::Unknown92;   // VK_OEM_NEC_EQUAL
		case SDL_SCANCODE_KP_COMMA:     return InputKey::NumPadPeriod; // VK_DECIMAL, as Windows' layouts give it
		case SDL_SCANCODE_VOLUMEDOWN:   return InputKey::UnknownAE;   // VK_VOLUME_DOWN
		case SDL_SCANCODE_VOLUMEUP:     return InputKey::UnknownAF;   // VK_VOLUME_UP
		case SDL_SCANCODE_MUTE:
		case SDL_SCANCODE_AUDIOMUTE:    return InputKey::UnknownAD;   // VK_VOLUME_MUTE
		case SDL_SCANCODE_AUDIONEXT:    return InputKey::UnknownB0;   // VK_MEDIA_NEXT_TRACK
		case SDL_SCANCODE_AUDIOPREV:    return InputKey::UnknownB1;   // VK_MEDIA_PREV_TRACK
		case SDL_SCANCODE_AUDIOSTOP:    return InputKey::UnknownB2;   // VK_MEDIA_STOP
		case SDL_SCANCODE_AUDIOPLAY:    return InputKey::UnknownB3;   // VK_MEDIA_PLAY_PAUSE
		default:                        return InputKey::None;
	}
}

InputKey SDL2DisplayWindow::GameControllerButtonToInputKey(SDL_GameControllerButton button)
{
	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_DPAD_UP:       return InputKey::Up;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:     return InputKey::Down;
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:     return InputKey::Left;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:    return InputKey::Right;
		case SDL_CONTROLLER_BUTTON_A:             return InputKey::Enter;
		case SDL_CONTROLLER_BUTTON_B:             return InputKey::Backspace;
		case SDL_CONTROLLER_BUTTON_X:             return InputKey::Space;
		case SDL_CONTROLLER_BUTTON_Y:             return InputKey::Escape;
		case SDL_CONTROLLER_BUTTON_START:         return InputKey::Enter;
		case SDL_CONTROLLER_BUTTON_BACK:          return InputKey::Escape;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  return InputKey::Tab;
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return InputKey::Tab;
		default:                                  return InputKey::None;
	}
}

SDL_Scancode SDL2DisplayWindow::InputKeyToScancode(InputKey inputkey)
{
	switch (inputkey)
	{
		case InputKey::Backspace:     return SDL_SCANCODE_BACKSPACE;
		case InputKey::Tab:           return SDL_SCANCODE_TAB;
		case InputKey::OEMClear:      return SDL_SCANCODE_CLEAR;
		case InputKey::Enter:         return SDL_SCANCODE_RETURN;
		case InputKey::CapsLock:      return SDL_SCANCODE_CAPSLOCK;
		case InputKey::Unknown5B:     return SDL_SCANCODE_LGUI;
		case InputKey::Unknown5C:     return SDL_SCANCODE_RGUI;
		case InputKey::Unknown5D:     return SDL_SCANCODE_APPLICATION;
		case InputKey::UnknownA4:     return SDL_SCANCODE_LALT;
		case InputKey::UnknownA5:     return SDL_SCANCODE_RALT;
		case InputKey::Pause:         return SDL_SCANCODE_PAUSE;
		case InputKey::Escape:        return SDL_SCANCODE_ESCAPE;
		case InputKey::Space:         return SDL_SCANCODE_SPACE;
		case InputKey::PageUp:        return SDL_SCANCODE_PAGEUP;
		case InputKey::PageDown:      return SDL_SCANCODE_PAGEDOWN;
		case InputKey::End:           return SDL_SCANCODE_END;
		case InputKey::Home:          return SDL_SCANCODE_HOME;
		case InputKey::Left:          return SDL_SCANCODE_LEFT;
		case InputKey::Up:            return SDL_SCANCODE_UP;
		case InputKey::Right:         return SDL_SCANCODE_RIGHT;
		case InputKey::Down:          return SDL_SCANCODE_DOWN;
		case InputKey::Select:        return SDL_SCANCODE_SELECT;
		case InputKey::PrintScrn:     return SDL_SCANCODE_PRINTSCREEN;
		case InputKey::Execute:       return SDL_SCANCODE_EXECUTE;
		case InputKey::Insert:        return SDL_SCANCODE_INSERT;
		case InputKey::Delete:        return SDL_SCANCODE_DELETE;
		case InputKey::Help:          return SDL_SCANCODE_HELP;
		case InputKey::_0:            return SDL_SCANCODE_0;
		case InputKey::_1:            return SDL_SCANCODE_1;
		case InputKey::_2:            return SDL_SCANCODE_2;
		case InputKey::_3:            return SDL_SCANCODE_3;
		case InputKey::_4:            return SDL_SCANCODE_4;
		case InputKey::_5:            return SDL_SCANCODE_5;
		case InputKey::_6:            return SDL_SCANCODE_6;
		case InputKey::_7:            return SDL_SCANCODE_7;
		case InputKey::_8:            return SDL_SCANCODE_8;
		case InputKey::_9:            return SDL_SCANCODE_9;
		case InputKey::A:             return SDL_SCANCODE_A;
		case InputKey::B:             return SDL_SCANCODE_B;
		case InputKey::C:             return SDL_SCANCODE_C;
		case InputKey::D:             return SDL_SCANCODE_D;
		case InputKey::E:             return SDL_SCANCODE_E;
		case InputKey::F:             return SDL_SCANCODE_F;
		case InputKey::G:             return SDL_SCANCODE_G;
		case InputKey::H:             return SDL_SCANCODE_H;
		case InputKey::I:             return SDL_SCANCODE_I;
		case InputKey::J:             return SDL_SCANCODE_J;
		case InputKey::K:             return SDL_SCANCODE_K;
		case InputKey::L:             return SDL_SCANCODE_L;
		case InputKey::M:             return SDL_SCANCODE_M;
		case InputKey::N:             return SDL_SCANCODE_N;
		case InputKey::O:             return SDL_SCANCODE_O;
		case InputKey::P:             return SDL_SCANCODE_P;
		case InputKey::Q:             return SDL_SCANCODE_Q;
		case InputKey::R:             return SDL_SCANCODE_R;
		case InputKey::S:             return SDL_SCANCODE_S;
		case InputKey::T:             return SDL_SCANCODE_T;
		case InputKey::U:             return SDL_SCANCODE_U;
		case InputKey::V:             return SDL_SCANCODE_V;
		case InputKey::W:             return SDL_SCANCODE_W;
		case InputKey::X:             return SDL_SCANCODE_X;
		case InputKey::Y:             return SDL_SCANCODE_Y;
		case InputKey::Z:             return SDL_SCANCODE_Z;
		case InputKey::NumPad0:       return SDL_SCANCODE_KP_0;
		case InputKey::NumPad1:       return SDL_SCANCODE_KP_1;
		case InputKey::NumPad2:       return SDL_SCANCODE_KP_2;
		case InputKey::NumPad3:       return SDL_SCANCODE_KP_3;
		case InputKey::NumPad4:       return SDL_SCANCODE_KP_4;
		case InputKey::NumPad5:       return SDL_SCANCODE_KP_5;
		case InputKey::NumPad6:       return SDL_SCANCODE_KP_6;
		case InputKey::NumPad7:       return SDL_SCANCODE_KP_7;
		case InputKey::NumPad8:       return SDL_SCANCODE_KP_8;
		case InputKey::NumPad9:       return SDL_SCANCODE_KP_9;
		case InputKey::Separator:     return SDL_SCANCODE_SEPARATOR;
		case InputKey::NumPadPeriod:  return SDL_SCANCODE_KP_PERIOD;
		case InputKey::F1:            return SDL_SCANCODE_F1;
		case InputKey::F2:            return SDL_SCANCODE_F2;
		case InputKey::F3:            return SDL_SCANCODE_F3;
		case InputKey::F4:            return SDL_SCANCODE_F4;
		case InputKey::F5:            return SDL_SCANCODE_F5;
		case InputKey::F6:            return SDL_SCANCODE_F6;
		case InputKey::F7:            return SDL_SCANCODE_F7;
		case InputKey::F8:            return SDL_SCANCODE_F8;
		case InputKey::F9:            return SDL_SCANCODE_F9;
		case InputKey::F10:           return SDL_SCANCODE_F10;
		case InputKey::F11:           return SDL_SCANCODE_F11;
		case InputKey::F12:           return SDL_SCANCODE_F12;
		case InputKey::F13:           return SDL_SCANCODE_F13;
		case InputKey::F14:           return SDL_SCANCODE_F14;
		case InputKey::F15:           return SDL_SCANCODE_F15;
		case InputKey::F16:           return SDL_SCANCODE_F16;
		case InputKey::F17:           return SDL_SCANCODE_F17;
		case InputKey::F18:           return SDL_SCANCODE_F18;
		case InputKey::F19:           return SDL_SCANCODE_F19;
		case InputKey::F20:           return SDL_SCANCODE_F20;
		case InputKey::F21:           return SDL_SCANCODE_F21;
		case InputKey::F22:           return SDL_SCANCODE_F22;
		case InputKey::F23:           return SDL_SCANCODE_F23;
		case InputKey::F24:           return SDL_SCANCODE_F24;
		case InputKey::NumLock:       return SDL_SCANCODE_NUMLOCKCLEAR;
		case InputKey::ScrollLock:    return SDL_SCANCODE_SCROLLLOCK;
		case InputKey::LShift:        return SDL_SCANCODE_LSHIFT;
		case InputKey::RShift:        return SDL_SCANCODE_RSHIFT;
		case InputKey::LControl:      return SDL_SCANCODE_LCTRL;
		case InputKey::RControl:      return SDL_SCANCODE_RCTRL;
		case InputKey::Tilde:         return SDL_SCANCODE_GRAVE;
		case InputKey::Semicolon:     return SDL_SCANCODE_SEMICOLON;
		case InputKey::Equals:        return SDL_SCANCODE_EQUALS;
		case InputKey::Comma:         return SDL_SCANCODE_COMMA;
		case InputKey::Minus:         return SDL_SCANCODE_MINUS;
		case InputKey::Period:        return SDL_SCANCODE_PERIOD;
		case InputKey::Slash:         return SDL_SCANCODE_SLASH;
		case InputKey::LeftBracket:   return SDL_SCANCODE_LEFTBRACKET;
		case InputKey::Backslash:     return SDL_SCANCODE_BACKSLASH;
		case InputKey::RightBracket:  return SDL_SCANCODE_RIGHTBRACKET;
		case InputKey::SingleQuote:   return SDL_SCANCODE_APOSTROPHE;
		case InputKey::GreyStar:      return SDL_SCANCODE_KP_MULTIPLY;
		case InputKey::GreyPlus:      return SDL_SCANCODE_KP_PLUS;
		case InputKey::GreyMinus:     return SDL_SCANCODE_KP_MINUS;
		case InputKey::GreySlash:     return SDL_SCANCODE_KP_DIVIDE;
		case InputKey::JoyZ:          return SDL_SCANCODE_NONUSBACKSLASH; // VK_OEM_102
		case InputKey::Unknown1C:     return SDL_SCANCODE_INTERNATIONAL4;
		case InputKey::Unknown1D:     return SDL_SCANCODE_INTERNATIONAL5;
		case InputKey::LCommand:      return SDL_SCANCODE_LANG1;
		case InputKey::Unknown19:     return SDL_SCANCODE_LANG2;
		case InputKey::JoyPovLeft:    return SDL_SCANCODE_INTERNATIONAL2;
		case InputKey::Unknown92:     return SDL_SCANCODE_KP_EQUALS;
		case InputKey::UnknownAD:     return SDL_SCANCODE_MUTE;
		case InputKey::UnknownAE:     return SDL_SCANCODE_VOLUMEDOWN;
		case InputKey::UnknownAF:     return SDL_SCANCODE_VOLUMEUP;
		case InputKey::UnknownB0:     return SDL_SCANCODE_AUDIONEXT;
		case InputKey::UnknownB1:     return SDL_SCANCODE_AUDIOPREV;
		case InputKey::UnknownB2:     return SDL_SCANCODE_AUDIOSTOP;
		case InputKey::UnknownB3:     return SDL_SCANCODE_AUDIOPLAY;
		default:                      return SDL_SCANCODE_UNKNOWN;
	}
}
