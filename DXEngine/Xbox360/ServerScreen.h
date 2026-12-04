#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>

struct LogMessageLine;
class Engine;

// The Xbox 360's screen for a dedicated server, which has no window of its
// own and there no terminal for its log: what it serves and how it fares --
// the map, the console's address, the players, the ticks, the memory -- the
// log's last lines as they come, and a pad's Back to stop it, as a typed
// exit does. Drawn on the TV through xsdk's GPU layer and its text, at most
// 15 times a second, a draw waiting up to 100 ms for a front buffer to come
// off the screen.
class ServerScreen
{
public:
	static ServerScreen& Get();

	// A line of the log, from whichever thread logs it
	void AddLogLine(const LogMessageLine& line);
	// Once a frame of the server's loop; true once a pad's Back is pressed
	bool Tick(Engine* engine);
	// The display given back, as the engine ends
	void Close();

private:
	struct Line
	{
		std::string text;
		bool warning = false;
	};

	bool Open();
	void Draw(Engine* engine);
	bool BackPressed();

	std::mutex mutex;              // the log's lines, which any thread adds to
	std::deque<Line> lines;

	bool opened = false;
	bool failed = false;           // the display would not open: the screen gives up, the server runs on
	uint32_t width = 0, height = 0;
	bool backHeld = false;
	std::chrono::steady_clock::time_point started, lastDraw, lastFigures;
	bool startedSet = false;

	// The figures, read once a second
	std::string address;           // the console's, once XAM has given it one
	uint32_t freeMB = 0, heapMB = 0, imageMB = 0;
};
