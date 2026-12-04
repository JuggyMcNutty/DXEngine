#include "Precomp.h"
#include "Xbox360/ServerScreen.h"
#include "Engine.h"
#include "Network/NetDriver.h"
#include "Package/Package.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Utils/Logger.h"
#include "dxe_version.h"
#include <xsdk/gpu.h>
#include <xsdk/kernel.h>
#include <xsdk/net.h>
#include <xsdk/present.h>
#include <xsdk/text.h>
#include <arpa/inet.h>
#include <cstdio>

namespace
{
	constexpr size_t KeptLines = 200;
	constexpr int Margin = 20;                   // pixels, each side
	constexpr uint32_t Background = 0xFF101820;
	constexpr uint32_t Heading = 0xFFFFFFFF;
	constexpr uint32_t Label = 0xFF8FA6B8;
	constexpr uint32_t Value = 0xFFE8EEF2;
	constexpr uint32_t LogText = 0xFFB8C4CC;
	constexpr uint32_t Warning = 0xFFFFB347;
	constexpr uint32_t Rule = 0xFF3A4A58;
	constexpr auto DrawEvery = std::chrono::milliseconds(66);
	constexpr auto FiguresEvery = std::chrono::seconds(1);

	bool IsWarning(const std::string& text)
	{
		return text.find("rror") != std::string::npos || text.find("ailed") != std::string::npos ||
			text.find("Accessed None") != std::string::npos || text.find("Warning") != std::string::npos;
	}

	std::string Clip(const std::string& text, size_t columns)
	{
		return text.size() <= columns ? text : text.substr(0, columns - 1) + "~";
	}
}

ServerScreen& ServerScreen::Get()
{
	static ServerScreen screen;
	return screen;
}

void ServerScreen::AddLogLine(const LogMessageLine& line)
{
	std::string text = line.Source.empty() ? line.Text : "[" + line.Source + "] " + line.Text;
	bool warning = IsWarning(text);
	std::lock_guard<std::mutex> lock(mutex);
	lines.push_back({ std::move(text), warning });
	while (lines.size() > KeptLines)
		lines.pop_front();
}

bool ServerScreen::Open()
{
	if (opened || failed)
		return opened;
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status))
	{
		failed = true;
		LogMessage("Server screen: no GPU (" + std::to_string((unsigned)status) + "): the server runs on without it");
		return false;
	}
	status = xsdk_present_open(XSDK_DISPLAY_720P, 3, 1, &width, &height);
	if (!NT_SUCCESS(status))
	{
		xsdk_gpu_close();
		failed = true;
		LogMessage("Server screen: no display (" + std::to_string((unsigned)status) + "): the server runs on without it");
		return false;
	}
	status = xsdk_text_open();
	if (!NT_SUCCESS(status))
	{
		xsdk_present_close();
		xsdk_gpu_close();
		failed = true;
		LogMessage("Server screen: no text (" + std::to_string((unsigned)status) + "): the server runs on without it");
		return false;
	}
	opened = true;
	return true;
}

// Any pad's Back, as it goes down
bool ServerScreen::BackPressed()
{
	bool held = false;
	for (uint32_t pad = 0; pad < 4; pad++)
	{
		INPUT_STATE state = {};
		if (XamInputGetState(pad, 0, &state) == ERROR_SUCCESS && (state.gamepad.buttons & INPUT_GAMEPAD_BACK))
			held = true;
	}
	bool pressed = held && !backHeld;
	backHeld = held;
	return pressed;
}

bool ServerScreen::Tick(Engine* engine)
{
	auto now = std::chrono::steady_clock::now();
	if (!startedSet)
	{
		started = now;
		startedSet = true;
	}
	bool stop = BackPressed();
	if (now - lastDraw >= DrawEvery && Open())
	{
		lastDraw = now;
		Draw(engine);
	}
	return stop;
}

void ServerScreen::Draw(Engine* engine)
{
	auto now = std::chrono::steady_clock::now();
	if (lastFigures.time_since_epoch().count() == 0 || now - lastFigures >= FiguresEvery)
	{
		lastFigures = now;
		in_addr ip = {};
		if (xsdk_net_address(&ip) == 0)
		{
			char text[INET_ADDRSTRLEN] = {};
			inet_ntop(AF_INET, &ip, text, sizeof(text));
			address = text;
		}
		MM_QUERY_STATISTICS_RESULT memory = {};
		memory.size = sizeof(memory);
		if (NT_SUCCESS(MmQueryStatistics(&memory)))
		{
			freeMB = memory.title.available_pages / 256;
			heapMB = memory.title.heap_pages / 256;
			imageMB = memory.title.image_pages / 256;
		}
	}

	std::string map = engine->LevelPackage ? engine->LevelPackage->GetPackageName().ToString() : "none";
	std::string title = engine->LevelInfo ? ScriptToUTF8(engine->LevelInfo->Title()) : "";
	int port = engine->LevelNetDriver ? engine->LevelNetDriver->BoundPort : 0;
	size_t players = engine->LevelNetDriver ? engine->LevelNetDriver->ClientConnections.size() : 0;
	long long up = std::chrono::duration_cast<std::chrono::seconds>(now - started).count();

	// The text's columns: 10-pixel cells across the frame, 1280 at 720p, the
	// kernel's 640 on an interlaced output
	const int Columns = std::max(((int)width - 2 * Margin) / XSDK_TEXT_CELL_WIDTH, 20);
	char text[256];
	uint32_t frame = 0;
	if (!NT_SUCCESS(xsdk_present_begin(&frame, 100)))
		return;
	xsdk_gpu_set_target(width, height);

	int y = Margin;
	xsdk_text_draw(Margin, y, 2, Heading, "DXEngine dedicated server");
	y += 44;
	xsdk_text_draw(Margin, y, 1, Label, Clip(std::string("Deus Ex on the Xbox 360, engine ") + DXE_VERSION, Columns).c_str());
	y += 30;

	auto row = [&](const char* label, const std::string& value)
	{
		xsdk_text_draw(Margin, y, 1, Label, label);
		xsdk_text_draw(Margin + 120, y, 1, Value, Clip(value, Columns - 12).c_str());
		y += 22;
	};
	row("Map", title.empty() ? map : map + "  (" + title + ")");
	row("Address", address.empty() ? "waiting for the network" : address + ":" + std::to_string(port));
	snprintf(text, sizeof(text), "%u connected", (unsigned)players);
	row("Players", text);
	snprintf(text, sizeof(text), "%lld:%02lld:%02lld up, %.1f ticks a second", up / 3600, up / 60 % 60, up % 60, engine->CurrentTickRate);
	row("Running", text);
	snprintf(text, sizeof(text), "%u MB free, %u MB heap, %u MB image", (unsigned)freeMB, (unsigned)heapMB, (unsigned)imageMB);
	row("Memory", text);

	y += 8;
	xsdk_text_draw(Margin, y, 1, Rule, std::string(Columns, '-').c_str());
	y += 22;

	// The log's last lines that fit above the footer, the newest last
	int footer = (int)height - Margin - 20;
	int fit = std::max((footer - 12 - y) / 20, 0);
	// copied out under their lock and drawn outside it: a thread that logs
	// holds the log's lock while it adds a line here
	std::vector<Line> shown;
	{
		std::lock_guard<std::mutex> lock(mutex);
		size_t first = lines.size() > (size_t)fit ? lines.size() - fit : 0;
		shown.assign(lines.begin() + first, lines.end());
	}
	for (const Line& line : shown)
	{
		xsdk_text_draw(Margin, y, 1, line.warning ? Warning : LogText, Clip(line.text, Columns).c_str());
		y += 20;
	}

	xsdk_text_draw(Margin, footer, 1, Label, "Back: stop the server");

	xsdk_gpu_resolve(frame, width, height, Background);
	xsdk_present_end();
}

void ServerScreen::Close()
{
	if (!opened)
		return;
	opened = false;
	xsdk_text_close();
	xsdk_present_close();
	xsdk_gpu_close();
}
