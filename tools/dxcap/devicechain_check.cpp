// The render devices' chain (DXEngine/RenderDeviceChain.h) checked apart from
// the engine: which devices are tried for each one chosen, by the GL the
// platform draws by, and what starting them logs and returns, each device
// made to start or not. tools/dxcap/devicechain.sh builds and runs it:
//   g++ -std=c++20 -Wall -Wextra -I DXEngine -o <out>/devicechain_check tools/dxcap/devicechain_check.cpp
// A build that is never run where it is made, Android's or the Xbox 360's,
// proves the GL it draws by as it compiles, its builder naming it:
//   <the build's compiler and flags> -fsyntax-only -I DXEngine -DDEVICECHAIN_GL=GLES tools/dxcap/devicechain_check.cpp
// (GLES, OpenGL, or NoGL for a platform the engine has no GL device on)
#include "RenderDeviceChain.h"

#include <cstdio>
#include <new>
#include <stdexcept>

#ifdef DEVICECHAIN_GL
static_assert(ThisPlatformGL() == PlatformGL::DEVICECHAIN_GL, "this build's GL is not the one its builder names (DEVICECHAIN_GL)");
#endif

static int failed = 0;

static std::string Names(const std::vector<RenderDeviceType>& chain)
{
	std::string names;
	for (RenderDeviceType type : chain)
		names += (names.empty() ? "" : " > ") + std::string(RenderDeviceName(type));
	return names;
}

static void Same(const char* what, const std::string& got, const std::string& want)
{
	if (got == want)
		return;
	std::printf("FAIL %s:\n  got  \"%s\"\n  want \"%s\"\n", what, got.c_str(), want.c_str());
	failed++;
}

// The chain tried for a device chosen, by name
static void Chain(const char* what, RenderDeviceType chosen, PlatformGL gl, const char* want)
{
	Same(what, Names(RenderDeviceChain(chosen, gl)), want);
}

// A start of the chain with the devices of `broken` not starting: the
// devices tried, in order, the one that started, and the log
struct Started
{
	std::string tried;
	std::string drew;
	std::string log;
};

static Started Start(RenderDeviceType chosen, PlatformGL gl, const std::vector<RenderDeviceType>& broken)
{
	Started s;
	auto start = [&](RenderDeviceType type)
	{
		s.tried += (s.tried.empty() ? "" : " > ") + std::string(RenderDeviceName(type));
		for (RenderDeviceType b : broken)
			if (b == type)
				throw std::runtime_error(std::string("no ") + RenderDeviceName(type) + " here\n  at a stack's line\n  at another");
	};
	auto log = [&](const std::string& line) { s.log += line + "\n"; };
	try
	{
		s.drew = RenderDeviceName(StartRenderDevice(RenderDeviceChain(chosen, gl), start, log));
	}
	catch (const std::exception& e)
	{
		s.drew = std::string("thrown: ") + e.what();
	}
	return s;
}

// The same start with a log that throws at the line that holds `at`: the
// devices tried, how it ended (`drew`), and the lines logged before the throw
static Started StartLogThrows(RenderDeviceType chosen, PlatformGL gl, const std::vector<RenderDeviceType>& broken, const char* at)
{
	Started s;
	auto start = [&](RenderDeviceType type)
	{
		s.tried += (s.tried.empty() ? "" : " > ") + std::string(RenderDeviceName(type));
		for (RenderDeviceType b : broken)
			if (b == type)
				throw std::runtime_error(std::string("no ") + RenderDeviceName(type) + " here");
	};
	auto log = [&](const std::string& line)
	{
		if (line.find(at) != std::string::npos)
			throw std::runtime_error("the log is full");
		s.log += line + "\n";
	};
	try
	{
		s.drew = std::string("returned ") + RenderDeviceName(StartRenderDevice(RenderDeviceChain(chosen, gl), start, log));
	}
	catch (const std::exception& e)
	{
		s.drew = std::string("thrown: ") + e.what();
	}
	return s;
}

int main()
{
	using T = RenderDeviceType;
	using G = PlatformGL;

	// Vulkan, then the GL the platform's GPUs' drivers are made for, then
	// the software device; a platform with no GL the engine draws by, the
	// software device at once
	Chain("Vulkan where the GL is OpenGL", T::Vulkan, G::OpenGL, "Vulkan > GL > software");
	Chain("Vulkan where the GL is OpenGL ES", T::Vulkan, G::GLES, "Vulkan > GL ES > software");
	Chain("Vulkan where there is no GL", T::Vulkan, G::NoGL, "Vulkan > software");

	// A GL device chosen, or D3D11: the software device in its place, as
	// before, nothing above it and not the other GL; the software device
	// chosen, alone
	for (G gl : { G::OpenGL, G::GLES, G::NoGL })
	{
		Chain("GL chosen", T::OpenGL, gl, "GL > software");
		Chain("GL ES chosen", T::GLES, gl, "GL ES > software");
		Chain("D3D11 chosen", T::D3D11, gl, "D3D11 > software");
		Chain("the software device chosen", T::Software, gl, "software");
	}

	// The device chosen starts: nothing else tried, nothing logged
	Started s = Start(T::Vulkan, G::OpenGL, {});
	Same("Vulkan starts: tried", s.tried, "Vulkan");
	Same("Vulkan starts: drew", s.drew, "Vulkan");
	Same("Vulkan starts: log", s.log, "");

	// Vulkan does not: the GL device tried in its place, and said to draw
	// there once it has started; the error's first line alone
	s = Start(T::Vulkan, G::OpenGL, { T::Vulkan });
	Same("no Vulkan: tried", s.tried, "Vulkan > GL");
	Same("no Vulkan: drew", s.drew, "GL");
	Same("no Vulkan: log", s.log,
		"The Vulkan device did not start (no Vulkan here): the GL device is tried in its place\n"
		"The GL device draws in the Vulkan device's place\n");

	s = Start(T::Vulkan, G::GLES, { T::Vulkan });
	Same("no Vulkan, OpenGL ES: tried", s.tried, "Vulkan > GL ES");
	Same("no Vulkan, OpenGL ES: drew", s.drew, "GL ES");
	Same("no Vulkan, OpenGL ES: log", s.log,
		"The Vulkan device did not start (no Vulkan here): the GL ES device is tried in its place\n"
		"The GL ES device draws in the Vulkan device's place\n");

	// Neither: the software device, and one line with every device that
	// did not start and its error, the line the launchers read and show
	// ("the software device draws in its place")
	s = Start(T::Vulkan, G::OpenGL, { T::Vulkan, T::OpenGL });
	Same("no GPU device: tried", s.tried, "Vulkan > GL > software");
	Same("no GPU device: drew", s.drew, "software");
	Same("no GPU device: log", s.log,
		"The Vulkan device did not start (no Vulkan here): the GL device is tried in its place\n"
		"The Vulkan device did not start (no Vulkan here), nor the GL device in its place (no GL here): the software device draws in its place\n");
	s = Start(T::Vulkan, G::GLES, { T::Vulkan, T::GLES });
	Same("no GPU device, OpenGL ES: log", s.log,
		"The Vulkan device did not start (no Vulkan here): the GL ES device is tried in its place\n"
		"The Vulkan device did not start (no Vulkan here), nor the GL ES device in its place (no GL ES here): the software device draws in its place\n");

	// No GL to try, and a GL device chosen: as before the chain
	s = Start(T::Vulkan, G::NoGL, { T::Vulkan });
	Same("no Vulkan, no GL: tried", s.tried, "Vulkan > software");
	Same("no Vulkan, no GL: drew", s.drew, "software");
	Same("no Vulkan, no GL: log", s.log, "The Vulkan device did not start (no Vulkan here): the software device draws in its place\n");
	s = Start(T::GLES, G::GLES, { T::GLES });
	Same("no GL ES chosen: tried", s.tried, "GL ES > software");
	Same("no GL ES chosen: drew", s.drew, "software");
	Same("no GL ES chosen: log", s.log, "The GL ES device did not start (no GL ES here): the software device draws in its place\n");

	// The software device chosen, and one that does not start after the
	// others: its error is the caller's, nothing caught
	s = Start(T::Software, G::OpenGL, {});
	Same("the software device: tried", s.tried, "software");
	Same("the software device: drew", s.drew, "software");
	Same("the software device: log", s.log, "");
	s = Start(T::Vulkan, G::OpenGL, { T::Vulkan, T::OpenGL, T::Software });
	Same("nothing starts: tried", s.tried, "Vulkan > GL > software");
	Same("nothing starts: drew", s.drew, "thrown: no software here\n  at a stack's line\n  at another");

	// A device's throw of any std::exception is its not starting, a
	// std::bad_alloc's among them
	{
		std::string tried, drew;
		auto start = [&](RenderDeviceType type)
		{
			tried += (tried.empty() ? "" : " > ") + std::string(RenderDeviceName(type));
			if (type == T::Vulkan)
				throw std::bad_alloc();
		};
		try
		{
			drew = RenderDeviceName(StartRenderDevice(RenderDeviceChain(T::Vulkan, G::OpenGL), start, [](const std::string&) {}));
		}
		catch (const std::exception& e)
		{
			drew = std::string("thrown: ") + e.what();
		}
		Same("a throw that is no runtime_error: tried", tried, "Vulkan > GL");
		Same("a throw that is no runtime_error: drew", drew, "GL");
	}

	// The log's own throw is no device's: a GL device that has started is
	// not taken for one that did not, nothing is started after it, and the
	// throw is the caller's
	{
		std::string tried, end;
		auto start = [&](RenderDeviceType type)
		{
			tried += (tried.empty() ? "" : " > ") + std::string(RenderDeviceName(type));
			if (type == T::Vulkan)
				throw std::runtime_error("no Vulkan here");
		};
		auto log = [](const std::string& line)
		{
			if (line.find("device's place") != std::string::npos)
				throw std::runtime_error("the log is full");
		};
		try
		{
			end = std::string("returned ") + RenderDeviceName(StartRenderDevice(RenderDeviceChain(T::Vulkan, G::OpenGL), start, log));
		}
		catch (const std::exception& e)
		{
			end = std::string("thrown: ") + e.what();
		}
		Same("the log throws once the GL device has started: tried", tried, "Vulkan > GL");
		Same("the log throws once the GL device has started: the end", end, "thrown: the log is full");
	}

	// And so at the log's two other lines, of a device that did not start:
	// the device after it is not started, and the throw is the caller's
	{
		Started t = StartLogThrows(T::Vulkan, G::OpenGL, { T::Vulkan }, "is tried in its place");
		Same("the log throws as the GL device is to be tried: tried", t.tried, "Vulkan");
		Same("the log throws as the GL device is to be tried: the end", t.drew, "thrown: the log is full");
		t = StartLogThrows(T::Vulkan, G::OpenGL, { T::Vulkan, T::OpenGL }, "the software device draws in its place");
		Same("the log throws as the software device is to draw: tried", t.tried, "Vulkan > GL");
		Same("the log throws as the software device is to draw: the end", t.drew, "thrown: the log is full");
		Same("the log throws as the software device is to draw: log", t.log,
			"The Vulkan device did not start (no Vulkan here): the GL device is tried in its place\n");
	}

	// A start's throw that is no std::exception is no device's not starting
	// either: nothing is tried in its place, and the throw is the caller's
	{
		std::string tried, end;
		auto start = [&](RenderDeviceType type)
		{
			tried += (tried.empty() ? "" : " > ") + std::string(RenderDeviceName(type));
			if (type == T::Vulkan)
				throw 42;
		};
		try
		{
			end = std::string("returned ") + RenderDeviceName(StartRenderDevice(RenderDeviceChain(T::Vulkan, G::OpenGL), start, [](const std::string&) {}));
		}
		catch (const std::exception& e)
		{
			end = std::string("thrown: ") + e.what();
		}
		catch (int number)
		{
			end = "thrown: the number " + std::to_string(number);
		}
		Same("a throw that is no std::exception: tried", tried, "Vulkan");
		Same("a throw that is no std::exception: the end", end, "thrown: the number 42");
	}

	// This build's GL, where the check is built for: OpenGL ES on Android
	// and ARM Linux, whose GPUs' drivers have no desktop GL; desktop OpenGL
	// on a PC, Linux's or Windows'; none anywhere else, the Xbox 360's
#if defined(__ANDROID__)
	Chain("this build's GL, Android's", T::Vulkan, ThisPlatformGL(), "Vulkan > GL ES > software");
#elif defined(__linux__) && (defined(__aarch64__) || defined(__arm__))
	Chain("this build's GL, ARM Linux's", T::Vulkan, ThisPlatformGL(), "Vulkan > GL ES > software");
#elif defined(__linux__)
	Chain("this build's GL, a Linux PC's", T::Vulkan, ThisPlatformGL(), "Vulkan > GL > software");
#elif defined(_WIN32)
	Chain("this build's GL, Windows'", T::Vulkan, ThisPlatformGL(), "Vulkan > GL > software");
#else
	Chain("this build's GL, none", T::Vulkan, ThisPlatformGL(), "Vulkan > software");
#endif

	if (failed)
	{
		std::printf("%d check(s) failed\n", failed);
		return 1;
	}
	std::printf("ok\n");
	return 0;
}
