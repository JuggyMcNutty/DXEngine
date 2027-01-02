
#include "Precomp.h"
#include "Utils/Exception.h"
#include "Utils/Logger.h"
#include "Utils/CommandLine.h"
#include "GameApp.h"
#include "GameFolder.h"
#include "LauncherLine.h"
#include "OriginalCommandLine.h"
#include "Engine.h"
#include "NativesAudit.h"
#include "UI/WidgetResourceData.h"
#include "UI/ErrorWindow/ErrorWindow.h"
#include "Utils/File.h"
#include "Utils/PEIcon.h"
#include "dxe_version.h"
#include <stdexcept>
#include <iostream>
#include <cstring>
#include <clocale>
#include <locale>
#include <vector>
#ifndef _WIN32
#include <cerrno>
#include <unistd.h>
#ifdef __XSDK__
#include <xsdk/xam.h>
#include "Xbox360/ServerScreen.h"
#include "Xbox360/StartScreen.h"
#endif
#else
#include <algorithm>
#include "Utils/UTF16.h"
#endif
#include "Utils/Logger.h"

// What a launcher can rely on this build to do, beyond the original's
// command line: --userdir; a start URL of ?loadgame=N, a save loaded; the
// .int files read from the paths' folders, a mod's from its own; --system,
// a mod's own System folder that it runs from; a game folder whose
// executable is of no known hash taken by its packages (bugs.md D.89);
// OpenLink, a server's link opened from a game on a server alone (D.96);
// DXL_LAUNCHER_MARK_FD, the launcher's mark held to the game's end and
// kept from what it starts (D.95); Settings.json's RenderDevice.Device, the
// GPU the Vulkan device takes by a part of its name (bugs.md REN.79);
// --audit-natives, the natives a folder's packages declare that the engine
// lacks (NativesAudit.h); Settings.json's Gamepad.DXController, the pad as
// the DXController mod's scripts take it (DXControllerPad); join-handback, a
// join that DXController's DeusEx.u cannot make handed to the launcher as
// "join <url>" where DXL_LAUNCHER_JOIN asks for it (bugs.md ENG.74).
static const char* const Features = "userdir loadgame-url int-paths system game-by-packages open-link launcher-mark vulkan-device audit-natives dxcontroller-pad join-handback";

int GameApp::main(Array<std::string> args)
{
	// The C locale, C's and C++'s, which the engine's text takes for its own
	// (a float's '.', a name's fold of A to Z alone), as no module of the
	// original's game sets one (core-dll.md, names hashed and compared): a
	// guard, the locale nothing in the engine changes (bugs.md ENG.56)
	std::setlocale(LC_ALL, "C");
	std::locale::global(std::locale::classic());

	// --version: which engine this is and what it can do, for a launcher
	// to check before it starts one (and before anything is loaded).
	for (const std::string& arg : args)
	{
		if (arg == "--version")
		{
			std::cout << "DXEngine " << DXE_VERSION << "\nfeatures: " << Features << std::endl;
			return 0;
		}
	}

	// --audit-natives=<dir>: the natives a folder's packages declare that the
	// engine lacks, for a launcher to ask of a mod before it is played; no
	// display, sound or level, and nothing written, not even the last run's
	// log (NativesAudit.h)
	{
		CommandLine cmd(args);
		if (cmd.HasArg("", "--audit-natives"))
		{
			commandline = &cmd;
			int code = NativesAudit::Run(cmd.GetArg("", "--audit-natives"));
			commandline = nullptr;
			return code;
		}
	}

	int exitcode = 0;
	std::string relaunchLine;
	GameLaunchInfo game; // once known, the error window shows its icon
	bool widgets = false; // the display backend, DXEngine.pk3 and the theme are up
	bool windowSystem = false; // a window can open: the error window's too
	// Read while the command line lives: the try block's end destroys it
	// before its handler runs
	bool noLauncher = false;
	// The log's lines that are an error out of Run, logged as it ended: none
	// while the two are equal
	size_t errorLogBegin = 0, errorLogEnd = 0;

	try
	{
		CommandLine cmd(args);
		commandline = &cmd;
		noLauncher = commandline->HasArg("-n", "--no-launcher");

		// --userdir: the engine's own folder, in place of
		// ~/.config/DXEngine (Directory::engineUserDir).
		if (commandline->HasArg("", "--userdir"))
		{
			std::string userDir = commandline->GetArg("", "--userdir");
			if (userDir.empty())
				throw std::runtime_error("--userdir needs a folder: --userdir=<dir>");
			Directory::create(userDir);
			Directory::setEngineUserDir(userDir);
		}

		// The original's command line, from the launcher that started us, and
		// the line back to it (OriginalCommandLine, LauncherLine).
		if (commandline->HasArg("", "--cmdline"))
			OriginalCommandLine::Get().Set(commandline->GetArg("", "--cmdline"));
		LauncherLine::Get().Hello();

		// Stream the engine log to stderr in headless mode. Without this the
		// log only surfaces inside the modal error window, which is no use on
		// a test rig or an embedded target -- and LogUnimplemented() is exactly
		// how we find out which natives a game still needs.
#ifdef __XSDK__
		// The Xbox 360: each line to a dedicated server's screen
		// (Xbox360/ServerScreen.cpp), a game having none, the log writing
		// each onto stderr itself, the title's log beside the .xex
		// (Utils/Logger.cpp)
		if (commandline->HasArg("", "--server") || OriginalCommandLine::Get().Param("server"))
		{
			Logger::Get()->SetCallback([](const LogMessageLine& line)
			{
				ServerScreen::Get().AddLogLine(line);
			});
		}
#else
		if (commandline->HasArg("-n", "--no-launcher") || commandline->HasArg("-v", "--verbose"))
		{
			Logger::Get()->SetCallback([](const LogMessageLine& line)
			{
				std::cerr << "[" << line.Source << "] " << line.Text << std::endl;
			});
		}
#endif

		// The display backend, DXEngine.pk3 and the theme, inside the try: a
		// failure here ("Could not open DXEngine.pk3", SDL's) is reported as
		// every other, with the prefix the launcher reads, after the hello
		// and with the log; before, it left through main's own catch.
		windowSystem = InitWidgetResources("dark");
		widgets = true;

		// The engine's own folder made here: none for --help (bugs.md ENG.48)
		if (!commandline->HasArg("-h", "--help") && ErrorWindow::CheckCrashReporter())
			return 0;

		// Every option the engine takes but MSVC's build's --showcrashreport,
		// its crash reporter's relaunch (ENGINE.md, running it)
		if (commandline->HasArg("-h", "--help"))
		{
			std::cout <<
				"DXEngine [<options>] [<game folder>]\n"
				"  -u, --url=<map>       the map to start, or a server's address\n"
				"  --server              a dedicated server of the --url map\n"
				"  --lanplay             with --server, the LAN tick rate\n"
				"  --ini=<file>          the ini read and written back, as the original's INI=\n"
				"  --userini=<file>      the user ini, as the original's USERINI=\n"
				"  --system=<dir>        a mod's own System folder that it runs from: its\n"
				"                        relative paths, config files and text from there\n"
				"  --cmdline=<line>      the original's command line, as a launcher passes it\n"
				"  --userdir=<dir>       the engine's own folder: its settings, log and shots\n"
				"  --timeline=<file>     keys, text, a pad, the pointer and commands at set times\n"
				"  -n, --no-launcher     the log on stderr, an error there alone, no error window\n"
				"  -v, --verbose         the log on stderr\n"
				"  --version             the engine's version and features\n"
				"  --audit-natives=<dir> the natives the packages in <dir> declare that the engine\n"
				"                        lacks, read with the game's, and exits\n"
				"  -h, --help            these options\n"
				"An option that takes a value takes the next word when it has no '='.\n"
				"With no game folder, the game whose System folder it starts in (on Windows,\n"
				"else the registry's).\n";
			return 0;
		}

		GameFolderSelection::UpdateList();
		if (GameFolderSelection::Games.empty())
		{
			// A failure, reported as every other (the error window, the
			// launcher's prefix, a failing exit code), not a clean quit
			// after one line on stdout
			throw std::runtime_error(GameFolderSelection::NotFound);
		}
		else
		{
			std::cout << "Launching " << GameFolderSelection::Games[0].gameName
			          << " " << GameFolderSelection::Games[0].gameVersionString
			          << std::endl;
			GameLaunchInfo info = GameFolderSelection::GetLaunchInfo(0);
			game = info;
			// The last run's log is this run's from here on (Logger)
			Logger::Get()->BeginLastRun();
#ifdef __XSDK__
			// The console's TV not black while the packages load: until the
			// game's window (Engine::Run); a server's address with no
			// password shown (bugs.md LPORT.29)
			if (!info.dedicatedServer)
			{
				std::string address = info.url.substr(0, info.url.find('?'));
				bool server = !address.empty() && address.find(':') != std::string::npos;
				StartScreen::Get().Begin(server ? "Joining " + address : "Loading");
			}
#endif
			Engine engine(info);
			try
			{
				engine.Run();
			}
			catch (const std::exception& e)
			{
				// Into the log before the engine saves it as it goes, on the
				// way to the catch below: the last run's log then holds the
				// error that ended the run
				errorLogBegin = Logger::Get()->GetLog().size();
				LogMessage(std::string("DXEngine error: ") + e.what());
				errorLogEnd = Logger::Get()->GetLog().size();
				throw;
			}
			relaunchLine = engine.RelaunchLine;
		}
		commandline = nullptr;
	}
	catch (const std::exception& e)
	{
		commandline = nullptr;
#ifdef __XSDK__
		StartScreen::Get().End();   // an error before the window: the screen down
#endif

		// Always report to stderr as well as the GUI. On a headless test rig or
		// an embedded target there may be no window to read the message in, and
		// a modal error window with nobody to close it just spins.
		exitcode = 1;
		const std::string errorLine = std::string("DXEngine error: ") + e.what();
		std::cerr << errorLine << std::endl;
#ifndef __XSDK__
		// Not the Xbox 360, whose log is on stderr line by line already
		// (Utils/Logger.cpp): a second copy, a write a line on the engine's
		// thread, before the hand-back
		size_t index = 0;
		for (const LogMessageLine& line : Logger::Get()->GetLog())
		{
			// The error's own lines, logged as Run ended, are the one above
			if (index < errorLogBegin || index >= errorLogEnd)
				std::cerr << "  log: " << line.Text << std::endl;
			index++;
		}
#endif
		// An error from before the engine ran saved no log, or one without
		// it: the last run's log with the error, where its folder is known
		if (errorLogBegin == errorLogEnd)
			LogMessage(errorLine);
		bool saved = Logger::Get()->SaveLastRun();
		if (widgets && windowSystem && !noLauncher)
		{
			std::vector<std::shared_ptr<Image>> icon;
			if (!game.gameRootFolder.empty())
				icon = PEIcon::OfGame(game.gameRootFolder, game.gameExecutableName);
			// The window's copy to the clipboard lasts, on X11 and Wayland,
			// only while the window does unless a clipboard manager keeps
			// it: the file that holds the same text is named
			std::string shown = e.what();
			if (saved)
				shown += "\n\nThis run's log: " + Logger::LastRunFilename();
			ErrorWindow::ExecModal(shown, Logger::Get()->GetLog(), {}, icon);
		}
#ifdef _WIN32
		else if (ErrorBox && !noLauncher)
		{
			MessageBoxW(nullptr, to_utf16(errorLine).c_str(), L"DXEngine", MB_OK | MB_ICONERROR);
		}
#endif
	}

	if (widgets)
		DeinitWidgetResources();
	if (exitcode == 0 && !relaunchLine.empty())
		Relaunch(args, relaunchLine);
	return exitcode;
}

void GameApp::Relaunch(const Array<std::string>& args, const std::string& line)
{
	// A RELAUNCH with no launcher to start (Engine::Relaunch): this engine
	// again, with the same options but the original's command line the
	// RELAUNCH named in place of its start (--cmdline, --url, --server,
	// --lanplay, --timeline).
	auto option = [](const std::string& arg, const char* name)
	{
		size_t n = std::strlen(name);
		return arg.compare(0, n, name) == 0 && (arg.size() == n || arg[n] == '=');
	};
	Array<std::string> next;
	for (size_t i = 0; i < args.size(); i++)
	{
		const std::string& arg = args[i];
		if (option(arg, "--cmdline") || option(arg, "--url") || option(arg, "-u") || option(arg, "--server") ||
			option(arg, "--lanplay") || option(arg, "--timeline") || option(arg, "--lockstep"))
		{
			// its value as the next word (CommandLine) goes with it
			if (CommandLine::TakesValue(arg) && i + 1 < args.size() && !args[i + 1].empty() && args[i + 1][0] != '-')
				i++;
			continue;
		}
		next.push_back(arg);
	}
	next.push_back("--cmdline=" + line);

#if defined(__XSDK__)
	// The Xbox 360: the engine's title again, the words its launch data, one
	// a line, as main reads them (MainGame.cpp); xsdk_launch returns only
	// where it cannot start it, the data too long among the reasons. The
	// --env= words this start took go with them: the environment they set
	// ends with the title (LauncherLine::EnvWords).
	std::string data;
	for (const std::string& word : LauncherLine::Get().EnvWords())
		data += word + "\n";
	for (const std::string& arg : next)
		data += arg + "\n";
	std::cerr << "Relaunch: game:\\DXEngine.xex --cmdline=" << line << std::endl;
	xsdk_launch("game:\\DXEngine.xex", data.data(), data.size());
	std::cerr << "Relaunch: " << std::strerror(errno) << std::endl;
#elif !defined(_WIN32)
	char path[4096];
	ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
	if (length <= 0)
	{
		std::cerr << "Relaunch: the engine's own path is unknown" << std::endl;
		return;
	}
	path[length] = 0;
	std::vector<char*> argv;
	argv.push_back(path);
	for (std::string& arg : next)
		argv.push_back(arg.data());
	argv.push_back(nullptr);
	std::cerr << "Relaunch: " << path << " --cmdline=" << line << std::endl;
	execv(path, argv.data());
	std::cerr << "Relaunch: " << std::strerror(errno) << std::endl;
#else
	// Windows has no exec: the engine is started again, its output where
	// this one's goes -- its standard handles, and no others, handed on --
	// and this one exits. Each word is quoted as CommandLineToArgvW splits
	// the line.
	std::vector<wchar_t> path(32768);
	DWORD length = GetModuleFileNameW(nullptr, path.data(), (DWORD)path.size());
	if (length == 0 || length >= path.size())
	{
		std::cerr << "Relaunch: the engine's own path is unknown" << std::endl;
		return;
	}
	auto quote = [](const std::wstring& word)
	{
		if (!word.empty() && word.find_first_of(L" \t\n\v\"") == std::wstring::npos)
			return word;
		std::wstring quoted = L"\"";
		size_t backslashes = 0;
		for (wchar_t c : word)
		{
			if (c == L'\\')
			{
				backslashes++;
				continue;
			}
			// backslashes before a quote are doubled, and the quote escaped
			quoted.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
			quoted.push_back(c);
			backslashes = 0;
		}
		quoted.append(backslashes * 2, L'\\');
		return quoted + L"\"";
	};
	std::wstring commandLine = L"\"" + std::wstring(path.data()) + L"\"";
	for (const std::string& arg : next)
		commandLine += L" " + quote(to_utf16(arg));

	HANDLE standard[3] = { GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE) };
	std::vector<HANDLE> inherit;
	for (HANDLE h : standard)
	{
		if (h && h != INVALID_HANDLE_VALUE && std::find(inherit.begin(), inherit.end(), h) == inherit.end() &&
			SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))
			inherit.push_back(h);
	}
	SIZE_T size = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
	std::vector<char> attributes(size);
	auto list = (LPPROC_THREAD_ATTRIBUTE_LIST)attributes.data();
	STARTUPINFOEXW startup = {};
	startup.StartupInfo.cb = sizeof(startup);
	bool listed = !inherit.empty() && InitializeProcThreadAttributeList(list, 1, 0, &size);
	if (listed && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit.data(), inherit.size() * sizeof(HANDLE), nullptr, nullptr))
	{
		startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
		startup.StartupInfo.hStdInput = standard[0];
		startup.StartupInfo.hStdOutput = standard[1];
		startup.StartupInfo.hStdError = standard[2];
		startup.lpAttributeList = list;
	}
	std::cerr << "Relaunch: " << from_utf16(path.data()) << " --cmdline=" << line << std::endl;
	PROCESS_INFORMATION process = {};
	bool inherits = startup.lpAttributeList != nullptr;
	if (CreateProcessW(path.data(), commandLine.data(), nullptr, nullptr, inherits, inherits ? EXTENDED_STARTUPINFO_PRESENT : 0,
		nullptr, nullptr, &startup.StartupInfo, &process))
	{
		CloseHandle(process.hThread);
		CloseHandle(process.hProcess);
	}
	else
	{
		std::cerr << "Relaunch: error " << GetLastError() << std::endl;
	}
	if (listed)
		DeleteProcThreadAttributeList(list);
#endif
}
