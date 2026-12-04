
#include "Precomp.h"
#include "GameApp.h"
#include "Utils/UTF16.h"
#include <iostream>
#include <vector>
#ifdef WIN32
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <timeapi.h>
#include <cstdio>
#include <cwctype>
#include <fcntl.h>
#include <io.h>
#endif

#ifdef WIN32

#ifdef _MSC_VER
#pragma comment(linker, "\"/manifestdependency:type='Win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "Ws2_32.lib")
#endif

class InitCOM
{
public:
	InitCOM()
	{
		HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		if (FAILED(result))
			Exception::Throw("CoInitializeEx(COINIT_APARTMENTTHREADED) failed");
	}

	~InitCOM()
	{
		CoUninitialize();
	}
};

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	try
	{
		Array<std::string> args;
		int argc = 0;
		LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
		if (argv)
		{
			for (int i = 1; i < argc; i++)
			{
				// A quoted folder ending in a backslash ("C:\Deus Ex\", as a
				// batch file's %~dp0 gives it) is read as an escaped quote, the
				// line's rest in the same word. No Windows path holds a quote:
				// a word not an option is cut at one before a blank, its
				// backslash given back, and the rest read again (bugs.md ENG.47)
				std::wstring arg = argv[i];
				size_t quote = arg.find(L'"');
				if (arg[0] != L'-' && quote != std::wstring::npos && (quote + 1 == arg.size() || iswspace(arg[quote + 1])))
				{
					args.push_back(from_utf16(arg.substr(0, quote) + L"\\"));
					int restc = 0;
					LPWSTR* rest = CommandLineToArgvW((L"x " + arg.substr(quote + 1)).c_str(), &restc);
					if (rest)
					{
						for (int j = 1; j < restc; j++)
							args.push_back(from_utf16(rest[j]));
						LocalFree(rest);
					}
					continue;
				}
				args.push_back(from_utf16(argv[i]));
			}
			LocalFree(argv);
		}

		// PerMonitorV2, as DXEngine.manifest asks it, the launcher's too; the
		// call fails, changing nothing, where the manifest has set it
		SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
		InitCommonControls();

		WORD winsock_version = MAKEWORD(2, 2);
		WSADATA wsaData;
		int err = WSAStartup(winsock_version, &wsaData);
		if (err != 0)
			Exception::Throw("Failed to initialize winsockets");

		InitCOM initCOM;

		// A windowed program is given no console: one started at a console's
		// prompt with no output of its own (a launcher's pipe, a file) writes
		// it to that console, --help, --version, the log and an error; one
		// with neither shows an error that comes before its error window can
		// open in a message box (GameApp::main; bugs.md ENG.46)
		auto nowhere = [](DWORD which) { HANDLE handle = GetStdHandle(which); return handle == nullptr || handle == INVALID_HANDLE_VALUE; };
		bool outputNowhere = nowhere(STD_OUTPUT_HANDLE);
		bool errorNowhere = nowhere(STD_ERROR_HANDLE);
		if ((outputNowhere || errorNowhere) && AttachConsole(ATTACH_PARENT_PROCESS))
		{
			if (outputNowhere)
				freopen("CONOUT$", "w", stdout);
			if (errorNowhere && freopen("CONOUT$", "w", stderr))
				errorNowhere = false;
		}

		// The log as Linux' engine writes it, its lines ended by \n alone,
		// where a launcher gave the engine its output.
		if (_fileno(stdout) >= 0)
			_setmode(_fileno(stdout), _O_BINARY);
		if (_fileno(stderr) >= 0)
			_setmode(_fileno(stderr), _O_BINARY);

		// Waits as long as they ask -- a frame's, the mixer's 2 ms -- where
		// Windows' timer otherwise ticks every 15.6 ms.
		timeBeginPeriod(1);
		GameApp app;
		app.ErrorBox = errorNowhere;
		int exitcode = app.main(std::move(args));
		timeEndPeriod(1);
		return exitcode;
	}
	catch (const std::exception& e)
	{
		MessageBoxW(0, to_utf16(e.what()).c_str(), to_utf16("Unhandled Exception").c_str(), MB_OK | MB_ICONEXCLAMATION);
		return 1;
	}
}

#elif defined(__XSDK__)

#include <xsdk/xam.h>
#include <xsdk/thread.h>
#include <xsdk/net.h>
#include "LauncherLine.h"
#include "Utils/Logger.h"
#include <cerrno>
#include <pthread.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>

// The title's sockets, read as XAM's network starts (xsdk's net.h): 64
// datagram sockets, where XAM's 8 left the game's server pings past the
// seventh link unbound (the Join Internet screen's DeusExServerPing, a
// UdpLink each, several at once), and XAM's 32 stream sockets and 16 KB
// buffers, what their memory costs the title unmeasured (bugs.md NET.47)
extern "C" const XsdkNetworkLimits xsdk_network_limits = { 32, 64, 0, 0 };

// The Xbox 360 starts a title with no command line: the engine's words are
// the launch data the title that started it gave it (xsdk_launch: DXLauncher's,
// or the engine's own RELAUNCH), else DXEngine.args beside it, one word a
// line; none where neither is. A path's backslashes become slashes, which
// xsdk takes as its own and the C++ library alone splits a path at
// (game:\Game, game:/Game), but in the original's command line and a start
// URL (--cmdline=, --url=, -u=), which are no paths: a player's name or a
// server's password keeps its own. A word --env=NAME=VALUE, the console's alone,
// sets that variable of the environment the console has none of, for the
// engine's development switches (DXE_VK_TRACE, DXE_VK_NO_BINDLESS, ...);
// --return-to=<title>, DXLauncher's, names the title the engine starts again
// as it ends, the hand-back its launch data (EngineThread).
static Array<std::string> ConsoleArgs()
{
	std::string text;
	char data[1024];
	size_t size = xsdk_launch_data(data, sizeof(data));
	if (size > 0)
	{
		text.assign(data, size);
	}
	else
	{
		std::ifstream file("game:\\DXEngine.args", std::ios::binary);
		text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}
	Array<std::string> args;
	for (size_t at = 0; at < text.size();)
	{
		size_t end = text.find('\n', at);
		if (end == std::string::npos)
			end = text.size();
		std::string word = text.substr(at, end - at);
		if (!word.empty() && word.back() == '\r')
			word.pop_back();
		if (word.compare(0, 10, "--cmdline=") != 0 && word.compare(0, 6, "--url=") != 0 && word.compare(0, 3, "-u=") != 0)
			std::replace(word.begin(), word.end(), '\\', '/');
		size_t equals = word.find('=', 6);
		if (word.compare(0, 6, "--env=") == 0 && equals != std::string::npos)
		{
			setenv(word.substr(6, equals - 6).c_str(), word.substr(equals + 1).c_str(), 1);
			LauncherLine::Get().KeepEnvWord(word);
		}
		else if (word.compare(0, 12, "--return-to=") == 0)
			LauncherLine::Get().SetReturnTo(word.substr(12));
		else if (!word.empty())
			args.push_back(word);
		at = end + 1;
	}
	return args;
}

// The hand-back: DXLauncher's title started again, its launch data the lines
// the launcher's line kept (hello, ready, a relaunch) and how the engine
// ended, as DXLauncher's wait on the game takes them on a desktop (its
// platform/xbox360/process.c). Made in a buffer of the title's own, no memory
// asked for: the engine may be ending for want of it (bugs.md ENG.63). Lines
// past the launch data's room, or a launch XAM refuses, leave the status
// alone, which DXLauncher takes as a hand-back too. Returns only where the
// launcher's title cannot start.
static void HandBack(int status)
{
	const std::string& returnTo = LauncherLine::Get().ReturnTo();
	if (returnTo.empty())
		return;
	static char data[XSDK_LAUNCH_DATA_MAX_BYTES];
	const std::string& kept = LauncherLine::Get().Kept();
	int size = snprintf(data, sizeof(data), "%sstatus %d\n", kept.c_str(), status);
	if (size > 0 && (size_t)size < sizeof(data))
		xsdk_launch(returnTo.c_str(), data, (size_t)size);
	size = snprintf(data, sizeof(data), "status %d\n", status);
	xsdk_launch(returnTo.c_str(), data, (size_t)size);
	fprintf(stderr, "The launcher's title did not start: %s: %s\n", returnTo.c_str(), strerror(errno));
}

// An exception no thread caught -- the sound's, the log's writer's, a scene
// worker's, the device's --, or a noexcept broken: the C++ library's
// terminate, whose abort would end the title for the dashboard, DXLauncher
// never started again. The log's lines not yet written, where its lock is
// free, then the hand-back, a failing status; once.
static void OnTerminate()
{
	static std::atomic<bool> entered{ false };
	if (!entered.exchange(true))
	{
		fprintf(stderr, "DXEngine error: an exception no thread caught ended the engine\n");
		Logger::Get()->WriteQueuedNow();
		HandBack(1);
	}
	abort();
}

// The engine on a thread of its own, with the 16 MB of stack the scripts'
// recursion takes (bugs.md VM.36), a stack overflow hanging the console. The
// title's own stack size is every thread's there, each stack committed whole,
// so the title keeps xsdk's 1 MB (CMakeLists.txt) and its main thread waits
// on this one. The whole engine runs here, the log's main thread among it.
static void* EngineThread(void* result)
{
	std::set_terminate(OnTerminate);
	try
	{
		Array<std::string> args = ConsoleArgs();
		// DXE_DEBUG_PRIORITY, a development aid: the engine's thread at idle
		// priority, under the debug monitor's, so that an engine spinning
		// leaves xbdm answering, the threads' places read and the console
		// sent back to the dashboard from the PC, the game yielding to every
		// other thread for it
		if (std::getenv("DXE_DEBUG_PRIORITY"))
			xsdk_thread_set_priority(XSDK_CURRENT_THREAD, XSDK_PRIORITY_MIN, nullptr);
		GameApp app;
		*(int*)result = app.main(args);
	}
	catch (const std::exception& e)
	{
		std::cout << e.what() << std::endl;
		*(int*)result = 1;
	}
	catch (...)
	{
		*(int*)result = 1;
	}
	// The log's writer stopped, what it holds written, before the title goes
	// (Utils/Logger.cpp, bugs.md ENG.66)
	try
	{
		Logger::Get()->StopWriter();
	}
	catch (...)
	{
	}
	// The hand-back, however the engine ended -- an exception thrown as it
	// reported one, out of memory in the report itself, among them (bugs.md
	// ENG.63)
	HandBack(*(int*)result);
	return nullptr;
}

int main(int argc, char** argv)
{
	int result = 1;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 16 * 1024 * 1024);
	pthread_t thread;
	int made = pthread_create(&thread, &attr, EngineThread, &result);
	pthread_attr_destroy(&attr);
	if (made != 0)
	{
		std::cout << "The engine's thread was not made: " << strerror(made) << std::endl;
		return 1;
	}
	pthread_join(thread, nullptr);
	return result;
}

#else

#include <csignal>

// A write to a pipe whose reader is gone (the log on stderr through a pipe,
// its reader closed) fails, where SIGPIPE would kill the engine before it
// writes its inis back: a handler that does nothing, not SIG_IGN, so that a
// program the engine starts gets the default again (bugs.md ENG.45)
static void OnBrokenPipe(int)
{
}

int main(int argc, char** argv)
{
	struct sigaction brokenPipe = {};
	brokenPipe.sa_handler = OnBrokenPipe;
	sigemptyset(&brokenPipe.sa_mask);
	sigaction(SIGPIPE, &brokenPipe, nullptr);

	try
	{
		Array<std::string> args;
		for (int i = 1; i < argc; i++)
			args.push_back(argv[i]);

		GameApp app;
		return app.main(std::move(args));
	}
	catch (const std::exception& e)
	{
		std::cout << e.what() << std::endl;
		return 1;
	}
}

#endif
