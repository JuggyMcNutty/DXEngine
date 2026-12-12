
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

#elif defined(__ANDROID__)

#include <android/log.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

// Android starts Java, never a program: SDL3's activity loads this library,
// libmain.so, and calls SDL_main on a Java thread of its own, its words the
// intent's (the port's DXActivity). The engine runs on a thread made here
// with the 16 MB stack Windows' build reserves (bugs.md VM.36), the Java
// thread's some 1 MB holding no deep script; the log, the engine's stdout
// and stderr, to logcat as DXEngine's lines.

static void OnBrokenPipe(int)
{
}

// The launcher's log of the game (DXL_LOG_FILE, the launcher's start's),
// what the engine writes appended there as it goes to logcat
static int LogFile = -1;
// The pump's thread and the pipe's writing ends it reads: closed at the
// run's end, the pump drains the pipe and ends, all of it in the log
static pthread_t LogPumpThread;
static bool LogPumping = false;
static int SavedStdout = -1, SavedStderr = -1;

// Each line written to stdout or stderr, to logcat
static void* LogPump(void* fdp)
{
	int fd = (int)(intptr_t)fdp;
	std::string line;
	char buffer[4096];
	for (;;)
	{
		ssize_t got = read(fd, buffer, sizeof(buffer));
		if (got <= 0)
			break;
		if (LogFile >= 0)
		{
			ssize_t wrote = write(LogFile, buffer, (size_t)got);
			(void)wrote;
		}
		for (ssize_t i = 0; i < got; i++)
		{
			if (buffer[i] == '\n')
			{
				__android_log_write(ANDROID_LOG_INFO, "DXEngine", line.c_str());
				line.clear();
			}
			else
			{
				line.push_back(buffer[i]);
			}
		}
	}
	if (!line.empty())
		__android_log_write(ANDROID_LOG_INFO, "DXEngine", line.c_str());
	return nullptr;
}

static void LogToLogcat()
{
	if (const char* path = std::getenv("DXL_LOG_FILE"))
		LogFile = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
	int fds[2];
	if (pipe(fds) != 0)
		return;
	setvbuf(stdout, nullptr, _IOLBF, 0);
	setvbuf(stderr, nullptr, _IONBF, 0);
	SavedStdout = dup(STDOUT_FILENO);
	SavedStderr = dup(STDERR_FILENO);
	dup2(fds[1], STDOUT_FILENO);
	dup2(fds[1], STDERR_FILENO);
	close(fds[1]);
	LogPumping = pthread_create(&LogPumpThread, nullptr, LogPump, (void*)(intptr_t)fds[0]) == 0;
}

// Everything written so far into the log and logcat: the pipe's writing
// ends closed (stdout and stderr put back as they were), the pump drained
static void LogDrain()
{
	if (!LogPumping)
		return;
	std::cout.flush();
	std::fflush(stdout);
	std::fflush(stderr);
	if (SavedStdout >= 0)
		dup2(SavedStdout, STDOUT_FILENO);
	if (SavedStderr >= 0)
		dup2(SavedStderr, STDERR_FILENO);
	pthread_join(LogPumpThread, nullptr);
	LogPumping = false;
	if (LogFile >= 0)
	{
		close(LogFile);
		LogFile = -1;
	}
}

struct GameRun
{
	Array<std::string> Args;
	int ExitCode = 1;
};

static void* RunGame(void* p)
{
	GameRun* run = (GameRun*)p;
	try
	{
		GameApp app;
		run->ExitCode = app.main(std::move(run->Args));
	}
	catch (const std::exception& e)
	{
		std::cout << e.what() << std::endl;
		run->ExitCode = 1;
	}
	return nullptr;
}

extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv)
{
	static bool logging = false;
	if (!logging)
	{
		LogToLogcat();
		logging = true;
	}

	struct sigaction brokenPipe = {};
	brokenPipe.sa_handler = OnBrokenPipe;
	sigemptyset(&brokenPipe.sa_mask);
	sigaction(SIGPIPE, &brokenPipe, nullptr);

	// The launcher's folder for the game, as a program it starts runs in
	if (const char* workdir = std::getenv("DXL_WORKDIR"))
	{
		if (chdir(workdir) != 0)
			std::cout << "No folder " << workdir << std::endl;
	}

	GameRun run;
	for (int i = 1; i < argc; i++)
		run.Args.push_back(argv[i]);

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 16 * 1024 * 1024);
	pthread_t thread;
	int error = pthread_create(&thread, &attr, RunGame, &run);
	pthread_attr_destroy(&attr);
	if (error != 0)
	{
		std::cout << "The engine's thread could not be made" << std::endl;
		return 1;
	}
	pthread_join(thread, nullptr);
	LogDrain();
	// The launcher's end of the run: its exit code written where the start
	// asked (DXL_LAUNCHER_END), whole, once the log is out; none written is a
	// crash to the launcher
	if (const char* end = std::getenv("DXL_LAUNCHER_END"))
	{
		std::string part = std::string(end) + ".part";
		if (FILE* f = std::fopen(part.c_str(), "w"))
		{
			std::fprintf(f, "%d\n", run.ExitCode);
			bool ok = std::fclose(f) == 0;
			if (ok)
				std::rename(part.c_str(), end);
		}
	}
	return run.ExitCode;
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
