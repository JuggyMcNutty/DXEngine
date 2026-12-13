#include "Precomp.h"
#include "Xbox360/StartScreen.h"
#include "Utils/Logger.h"
#include <xsdk/gpu.h>
#include <xsdk/kernel.h>
#include <xsdk/present.h>
#include <xsdk/text.h>
#include <xsdk/thread.h>
#include <chrono>

namespace
{
	constexpr uint32_t Background = 0xFF000000;
	constexpr uint32_t Title = 0xFFFFFFFF;
	constexpr uint32_t Text = 0xFFB8C4CC;
	constexpr uint32_t FrameMs = 50;      // 20 frames a second: the dots, and little of the CPU
	constexpr uint32_t DotMs = 400;       // a dot more each, to three, then none

	// Centred across the frame at scale
	void Centred(uint32_t width, int32_t y, uint32_t scale, uint32_t argb, const std::string& text)
	{
		uint32_t w = 0, h = 0;
		xsdk_text_measure(text.c_str(), scale, &w, &h);
		xsdk_text_draw(((int32_t)width - (int32_t)w) / 2, y, scale, argb, text.c_str());
	}
}

StartScreen& StartScreen::Get()
{
	static StartScreen screen;
	return screen;
}

void StartScreen::Begin(const std::string& what)
{
	if (begun)
		return;
	begun = true;
	line = what;
	stop = false;
	thread = std::thread([this]() { Run(); });
}

void StartScreen::End()
{
	if (!begun)
		return;
	stop = true;
	if (thread.joinable())
		thread.join();
	begun = false;
}

void StartScreen::Run()
{
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status))
	{
		LogMessage("Start screen: no GPU (" + std::to_string((unsigned)status) + ")");
		return;
	}
	uint32_t width = 0, height = 0;
	status = xsdk_present_open(XSDK_DISPLAY_720P, 2, 1, &width, &height);
	if (!NT_SUCCESS(status))
	{
		xsdk_gpu_close();
		LogMessage("Start screen: no display (" + std::to_string((unsigned)status) + ")");
		return;
	}
	if (!NT_SUCCESS(xsdk_text_open()))
	{
		xsdk_present_close();
		xsdk_gpu_close();
		LogMessage("Start screen: no text");
		return;
	}

	auto started = std::chrono::steady_clock::now();
	while (!stop)
	{
		uint32_t frame = 0;
		if (NT_SUCCESS(xsdk_present_begin(&frame, 100)))
		{
			long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
			std::string dots(ms / DotMs % 4, '.');
			xsdk_gpu_set_target(width, height);
			int32_t middle = (int32_t)height / 2;
			Centred(width, middle - 70, 4, Title, "DEUS EX");
			// The dots after the text, its place held so it does not move
			Centred(width, middle + 20, 1, Text, line + dots + std::string(3 - dots.size(), ' '));
			xsdk_gpu_resolve(frame, width, height, Background);
			xsdk_present_end();
		}
		xsdk_thread_sleep(FrameMs);
	}

	xsdk_text_close();
	xsdk_present_close();
	xsdk_gpu_close();
}
