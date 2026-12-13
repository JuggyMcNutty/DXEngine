#pragma once

#include <atomic>
#include <string>
#include <thread>

// The Xbox 360's screen for the engine's start: the game's name and what it
// is starting -- "Loading", or "Joining <server>" for a start on a server's
// address -- with dots that move, from the title's start to the game's
// window, the packages' reads between taking some 12 s on the console with
// nothing else on the TV (deusex-launcher xbox360's ports/xbox360/README.md,
// the start; bugs.md LPORT.29). Drawn on a thread of its own through xsdk's
// GPU layer and its text, as the dedicated server's screen is; let go of,
// the GPU with it, before the render device takes the GPU (Engine::Run). A
// dedicated server has its own (ServerScreen).
class StartScreen
{
public:
	static StartScreen& Get();

	// Up, its thread started; what: the line under the name
	void Begin(const std::string& what);
	// Down, its thread joined, the GPU and the display let go: before
	// anything else takes them; again or never begun, nothing
	void End();

private:
	void Run();

	std::thread thread;
	std::atomic<bool> stop{ false };
	bool begun = false;
	std::string line;
};
