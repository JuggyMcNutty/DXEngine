#pragma once

#include "LauncherSettings.h"

#include <exception>
#include <functional>
#include <string>
#include <vector>

// Which devices are tried for the game's window, and in what order, where the
// one chosen does not start (Engine::CreateGameWindow; ENGINE.md, Which device
// draws). Kept apart from the engine so that a small program can check it
// (tools/dxcap/devicechain_check.cpp).

// The GL a platform's GPUs' drivers are made for, if the engine draws by one
// there: OpenGL ES on Android and ARM Linux, a handheld's driver having no
// desktop GL at all; desktop OpenGL on a PC, Linux's or Windows'; none on the
// Xbox 360 (NoGL: X11's headers make a macro of None)
enum class PlatformGL { NoGL, OpenGL, GLES };

// This build's, known as it compiles: a build never run where it is made, a
// console's or a phone's, proves its own by a static_assert
// (tools/dxcap/devicechain_check.cpp, DEVICECHAIN_GL)
constexpr PlatformGL ThisPlatformGL()
{
#if defined(__ANDROID__)
	return PlatformGL::GLES;
#elif defined(__linux__) && (defined(__aarch64__) || defined(__arm__))
	return PlatformGL::GLES;
#elif defined(__linux__) || defined(WIN32) || defined(_WIN32)
	return PlatformGL::OpenGL;
#else
	return PlatformGL::NoGL;
#endif
}

// A device's name as the log has it: "The Vulkan device", "the GL ES device"
inline const char* RenderDeviceName(RenderDeviceType type)
{
	switch (type)
	{
	default:
	case RenderDeviceType::Vulkan: return "Vulkan";
	case RenderDeviceType::D3D11: return "D3D11";
	case RenderDeviceType::OpenGL: return "GL";
	case RenderDeviceType::GLES: return "GL ES";
	case RenderDeviceType::Software: return "software";
	}
}

// The devices tried, in order: the one chosen; after the Vulkan device, the
// default and a new profile's, the platform's GL device, a GPU with no
// Vulkan driver, or none the engine can use, drawing by it still; the
// software device last, which starts anywhere. A GL device or D3D11 chosen
// has the software device alone after it, as the original's
// WindowedRenderDevice takes its GameRenderDevice's place.
inline std::vector<RenderDeviceType> RenderDeviceChain(RenderDeviceType chosen, PlatformGL gl)
{
	std::vector<RenderDeviceType> chain = { chosen };
	if (chosen == RenderDeviceType::Vulkan && gl == PlatformGL::OpenGL)
		chain.push_back(RenderDeviceType::OpenGL);
	else if (chosen == RenderDeviceType::Vulkan && gl == PlatformGL::GLES)
		chain.push_back(RenderDeviceType::GLES);
	if (chosen != RenderDeviceType::Software)
		chain.push_back(RenderDeviceType::Software);
	return chain;
}

// Starts the chain's devices in order, `start` throwing a std::exception for
// one that does not, until one starts, and returns it. Each that does not is
// logged with its error and what follows it, the line of the last GPU
// device's naming every one that did not start, each with its error: the
// launchers show that line alone. A GPU device that starts in another's place
// is said to draw there. The last device's error is the caller's, and so are
// a throw of `start`'s that is no std::exception and a throw of `log`'s,
// neither of them a device's not starting: nothing is started after either.
inline RenderDeviceType StartRenderDevice(const std::vector<RenderDeviceType>& chain, const std::function<void(RenderDeviceType)>& start, const std::function<void(const std::string&)>& log)
{
	std::string failed;
	for (size_t i = 0; i + 1 < chain.size(); i++)
	{
		// The device's start alone is tried
		std::string error;
		bool started = false;
		try
		{
			start(chain[i]);
			started = true;
		}
		catch (const std::exception& e)
		{
			// The error's first line, without the stack Exception::Throw adds
			error = e.what();
			error = error.substr(0, error.find('\n'));
		}
		if (started)
		{
			if (i > 0)
				log(std::string("The ") + RenderDeviceName(chain[i]) + " device draws in the " + RenderDeviceName(chain[0]) + " device's place");
			return chain[i];
		}
		if (failed.empty())
			failed = std::string("The ") + RenderDeviceName(chain[i]) + " device did not start (" + error + ")";
		else
			failed += std::string(", nor the ") + RenderDeviceName(chain[i]) + " device in its place (" + error + ")";
		// The software device's words are the ones the launchers and
		// the scripted runs look for (dxcap.sh): they are kept
		if (chain[i + 1] == RenderDeviceType::Software)
			log(failed + ": the software device draws in its place");
		else
			log(failed + ": the " + RenderDeviceName(chain[i + 1]) + " device is tried in its place");
	}
	start(chain.back());
	return chain.back();
}
