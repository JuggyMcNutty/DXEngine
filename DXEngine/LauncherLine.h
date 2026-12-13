#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The line to the launcher that started the engine, when one did: the
// recreated DeusEx, which stays for the game's whole run as the original's
// process does (deusex-launcher main's README, "The game and the launcher"),
// or DXLauncher, which waits on it so too (its docs/LAUNCHER.md).
// Its descriptor is DXL_LAUNCHER_FD in the environment, on Windows the
// value of an inherited pipe's handle; one text line a message. The engine
// says "hello" as it starts and "ready" once its first map is in -- the
// launcher's splash closes then -- and takes "TakeFocus" and "Open <url>",
// what a second launch forwarded, "OpenLink <host:port>", a server's link
// in it, opened only from a game on a server, and "Quit", the launcher's
// stop.
// "relaunch <line>" asks the launcher to start again with that command line
// once the game has exited, as the original's RELAUNCH starts DeusEx.exe;
// "join <url>" asks it to start the game again on that server, without
// DXController, where it said it takes one (DXL_LAUNCHER_JOIN; bugs.md
// ENG.74). Without the variable every call does nothing.
class LauncherLine
{
public:
	static LauncherLine& Get();

	void Hello();
	void Ready();
	void Relaunch(const std::string& commandLine);
	void Join(const std::string& url);
	// Whether the launcher takes a join handed back: it wired DXController
	// for this game (DXL_LAUNCHER_JOIN).
	bool TakesJoin();

	// Whether a launcher started the engine and is still on the line.
	bool Present() { return Open(); }

	// Each whole line that has come in, to onLine; never waits.
	void Poll(const std::function<void(const std::string&)>& onLine);

#ifdef __XSDK__
	// The Xbox 360 runs one title at a time: DXLauncher's title names itself
	// (--return-to=, MainGame.cpp) and ends, and the line is the lines the
	// engine would send, kept, which the engine hands back as it ends, the
	// launch data of the launcher's title started again; none come in.
	void SetReturnTo(const std::string& title) { returnTo = title; }
	const std::string& ReturnTo() const { return returnTo; }
	const std::string& Kept() const { return kept; }
	// The --env= words the title was started with (MainGame.cpp), which a
	// RELAUNCH of the engine's own gives its next start: the environment
	// they set ends with the title
	void KeepEnvWord(const std::string& word) { envWords.push_back(word); }
	const std::vector<std::string>& EnvWords() const { return envWords; }
#endif

private:
	bool Open();
	void Send(const std::string& line);

	// The descriptor, or on Windows the handle; -1 when there is none.
	intptr_t handle = -1;
	bool tried = false;
	std::string pending;
#ifdef __XSDK__
	std::string returnTo;
	std::string kept;
	std::vector<std::string> envWords;
#endif
};
